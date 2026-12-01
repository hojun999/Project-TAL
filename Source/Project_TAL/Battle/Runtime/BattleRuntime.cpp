#include "BattleRuntime.h"

#include "Battle/Damage/BattleDamageCalculator.h"
#include "Battle/Equipment/EquipmentSnapshotBuilder.h"
#include "Battle/Equipment/WeaponOperationResolver.h"
#include "Battle/Parts/PartStateResolver.h"
#include "Equipment/PartyEquipmentState.h"
#include "UnitDefinition.h"
#include "Project_TAL.h"
#include "UObject/StrongObjectPtr.h"

struct FPlannedDirectTarget
{
	FSkillDirectTargetResult Result;
	bool bAccumulatesDamageType = false;
	int32 TypeAccumulationAfterDamage = 0;
	TArray<FSecondaryDamageAllocation> SecondaryAllocations;
	TArray<FSecondaryDamageAllocation> DispersionAllocations;
};

// 동기 호출에만 존재한다. 실제 전투 상태나 난수 원본을 소유하지 않는다.
struct FSkillExecutionContext
{
	FBattleActionRequest ActionRequest;
	TArray<FName> TargetPartIds;
	TArray<FPlannedDirectTarget> DirectTargets;
	FBodyStateModifierResult BodyStateResult;
	TArray<FBodyStateModifierResult> HitBodyStateResults;
	EAttackType AttackType = EAttackType::Blunt;
	ESkillTargetMode TargetMode = ESkillTargetMode::Single;
	float BaseDamage = 0.0f;
	float HitChanceModifier = 0.0f;
	float FractureChance = 0.0f;
	float BleedingChance = 0.0f;
	float EquipmentDamageMultiplier = 1.0f;
	float WeaponOperationDamageMultiplier = 1.0f;
	float EquipmentAccuracyModifier = 0.0f;
	float WeaponOperationAccuracyModifier = 0.0f;
	bool bUnarmed = false;
	bool bAlwaysHits = false;
	FRandomStream RandomAfterExecution;
};

bool CalculateBodyStateModifiers(const FBattleUnitRuntime& Unit, const USkillDefinition& Skill,
	TConstArrayView<FName> PartIds, FBodyStateModifierResult& OutResult)
{
	OutResult = FBodyStateModifierResult();
	FBodyStateModifierResult Result;
	bool bHasFracture = false;
	for (const FName PartId : PartIds)
	{
		const FPartRuntime* Part = Unit.FindPart(PartId);
		if (!Part)
		{
			return false;
		}
		if (Part->State != EPartState::Severed)
		{
			++Result.RemainingPartCount;
			bHasFracture |= Part->Fracture.RemainingActivations > 0;
			if (Result.SourcePartId.IsNone() || Part->State > Result.WorstState)
			{
				Result.WorstState = Part->State;
				Result.SourcePartId = PartId;
			}
		}
	}
	if (Result.WorstState == EPartState::Disabled || Result.WorstState == EPartState::Damaged)
	{
		const bool bDamaged = Result.WorstState == EPartState::Damaged;
		const FPartStatePenalty Penalty = Skill.bOverrideBodyStatePenalties
			? (bDamaged ? Skill.DamagedPenalty : Skill.DisabledPenalty)
			: (bDamaged ? FPartStatePenalty{0.50f, -20.0f} : FPartStatePenalty{0.75f, -10.0f});
		Result.DamageMultiplier = Penalty.DamageMultiplier;
		Result.AccuracyModifier = Penalty.AccuracyModifier;
	}
	if (bHasFracture)
	{
		Result.DamageMultiplier *= 0.9;
		Result.AccuracyModifier -= 5.0f;
	}
	OutResult = Result;
	return true;
}

namespace
{
	EAttackType ResolveAttackType(const FBattleUnitRuntime& Unit, const USkillDefinition& Skill,
		const FRecordedPlayerAttack* MimicRecord)
	{
		if (MimicRecord)
		{
			return MimicRecord->AttackType;
		}
		return Unit.SlotId.Side == EBattleSide::Ally && Skill.ActionType == EBattleActionType::BasicAttack
			&& !Unit.EquipmentSnapshot.WeaponInstanceId.IsValid() ? EAttackType::Blunt : Skill.AttackType;
	}

	struct FHitCheckInput
	{
		double Accuracy = 0.0;
		double SkillModifier = 0.0;
		double WeaponModifier = 0.0;
		double PartStateModifier = 0.0;
		double Evasion = 0.0;
		double TargetSpeed = 0.0;
		double PartEvasionModifier = 0.0;
		double ConditionalAccuracyBonus = 0.0;
		bool bAlwaysHits = false;
	};
	double CalculateHitChance(const FHitCheckInput& Input)
	{
		if (Input.bAlwaysHits)
		{
			return 100.0;
		}
		const double EvasionValue = Input.Evasion + Input.TargetSpeed * 0.5 + Input.PartEvasionModifier;
		const double RawChance = Input.Accuracy + Input.SkillModifier + Input.WeaponModifier
			+ Input.PartStateModifier + Input.ConditionalAccuracyBonus - EvasionValue;
		// 68.5가 부동소수 오차로 68.4가 되지 않게 0.1%p 단위로 버리기 전에 작은 값을 더한다.
		return FMath::FloorToDouble(FMath::Clamp(RawChance, 5.0, 95.0) * 10.0 + 1e-4) / 10.0;
	}

	FHitCheckResult ResolveDirectHit(const FHitCheckInput& Input, const FGuid& TargetUnitInstanceId,
		const FName TargetPartId, FRandomStream& RandomStream)
	{
		FHitCheckResult Result;
		Result.TargetUnitInstanceId = TargetUnitInstanceId;
		Result.TargetPartId = TargetPartId;
		const double HitChance = CalculateHitChance(Input);
		Result.HitChance = static_cast<float>(HitChance);
		Result.Roll = RandomStream.RandRange(1, 1000);
		Result.bHit = Result.Roll <= FMath::RoundToInt32(HitChance * 10.0);
		return Result;
	}

	ESkillExecutionFailure ValidateSkillRequest(const UBattleRuntime& Runtime,
		const FSkillExecutionRequest& Request, FSkillExecutionContext& OutContext,
		FActionCommitResult& OutCommitResult, const FRecordedPlayerAttack* MimicRecord)
	{
		OutContext = FSkillExecutionContext();
		OutCommitResult = FActionCommitResult();
		FString DefinitionError;
		if (!Request.Skill || !Request.Skill->ValidateDefinition(DefinitionError))
		{
			return ESkillExecutionFailure::InvalidDefinition;
		}
		if (MimicRecord && (!MimicRecord->Definition
			|| (MimicRecord->AttackType != EAttackType::Blunt && MimicRecord->AttackType != EAttackType::Slash)
			|| MimicRecord->TargetMode < ESkillTargetMode::Single || MimicRecord->TargetMode > ESkillTargetMode::All
			|| !FMath::IsFinite(MimicRecord->BaseDamage) || MimicRecord->BaseDamage < 0.0f
			|| !FMath::IsFinite(MimicRecord->FractureChance) || MimicRecord->FractureChance < 0.0f || MimicRecord->FractureChance > 1.0f
			|| !FMath::IsFinite(MimicRecord->BleedingChance) || MimicRecord->BleedingChance < 0.0f || MimicRecord->BleedingChance > 1.0f
			|| MimicRecord->HitCount < 1))
		{
			return ESkillExecutionFailure::InvalidDefinition;
		}
		if (!Request.UnitInstanceId.IsValid() || Request.ExpectedRoundNumber <= 0
			|| !Request.TargetUnitInstanceId.IsValid() || Request.TargetPartId.IsNone()
			|| !FMath::IsFinite(Request.ConditionalAccuracyBonus) || Request.ConditionalAccuracyBonus < 0.0f)
		{
			return ESkillExecutionFailure::InvalidRequest;
		}
		OutContext.ActionRequest.UnitInstanceId = Request.UnitInstanceId;
		OutContext.ActionRequest.ExpectedRoundNumber = Request.ExpectedRoundNumber;
		OutContext.ActionRequest.Type = MimicRecord ? EBattleActionType::Skill : Request.Skill->ActionType;
		OutContext.ActionRequest.ActionPointCost = MimicRecord ? 0 : Request.Skill->ActionPointCost;
		OutContext.ActionRequest.bEndsActivation = MimicRecord ? false : Request.Skill->bEndsActivation;
		OutContext.TargetMode = MimicRecord ? MimicRecord->TargetMode : Request.Skill->TargetMode;
		OutContext.BaseDamage = MimicRecord ? MimicRecord->BaseDamage * 0.8f : Request.Skill->BaseDamage;
		OutContext.HitChanceModifier = MimicRecord ? 0.0f : Request.Skill->HitChanceModifier;
		OutContext.bAlwaysHits = MimicRecord ? false : Request.Skill->bAlwaysHits;
		OutContext.FractureChance = MimicRecord ? MimicRecord->FractureChance : Request.Skill->FractureChance;
		OutContext.BleedingChance = MimicRecord ? MimicRecord->BleedingChance : Request.Skill->BleedingChance;
		OutCommitResult.Failure = Runtime.CanExecuteAction(OutContext.ActionRequest);
		if (OutCommitResult.Failure != EBattleActionFailure::None)
		{
			return ESkillExecutionFailure::ActionRejected;
		}

		const FBattleUnitRuntime* Unit = Runtime.FindUnitRuntime(Request.UnitInstanceId);
		OutContext.AttackType = ResolveAttackType(*Unit, *Request.Skill, MimicRecord);
		if (!Unit->Definition->ValidateDefinition(DefinitionError))
		{
			return ESkillExecutionFailure::InvalidDefinition;
		}
		FBodyStateModifierResult& BodyState = OutContext.BodyStateResult;
		const bool bAlly = Unit->SlotId.Side == EBattleSide::Ally;
		const bool bBasicAttack = Request.Skill->ActionType == EBattleActionType::BasicAttack;
		const bool bWeaponAttack = bAlly && !MimicRecord
			&& (bBasicAttack || !Request.Skill->RequiredWeaponClassId.IsNone());
		if (bAlly && !MimicRecord && !Unit->EquipmentSnapshot.WeaponInstanceId.IsValid() && !bBasicAttack)
		{
			return ESkillExecutionFailure::UsagePartsUnavailable;
		}
		if (bWeaponAttack && !Unit->EquipmentSnapshot.WeaponInstanceId.IsValid())
		{
			if (!bBasicAttack)
			{
				return ESkillExecutionFailure::UsagePartsUnavailable;
			}
			OutContext.bUnarmed = true;
			OutContext.TargetMode = ESkillTargetMode::Single;
			OutContext.BaseDamage = 1.0f;
			OutContext.HitChanceModifier = 0.0f;
			OutContext.bAlwaysHits = false;
			OutContext.FractureChance = 0.01f;
			OutContext.BleedingChance = 0.0f;
			for (const EEquipmentSlot Slot : {EEquipmentSlot::RightArm, EEquipmentSlot::LeftArm})
			{
				const FName* PartId = Unit->Definition->EquipmentSlotPartIds.Find(Slot);
				FBodyStateModifierResult HitBodyState;
				if (!PartId || !CalculateBodyStateModifiers(*Unit, *Request.Skill,
					MakeArrayView(PartId, 1), HitBodyState))
				{
					return ESkillExecutionFailure::InvalidDefinition;
				}
				if (HitBodyState.RemainingPartCount > 0)
				{
					OutContext.HitBodyStateResults.Add(HitBodyState);
				}
			}
			if (OutContext.HitBodyStateResults.IsEmpty())
			{
				return ESkillExecutionFailure::UsagePartsUnavailable;
			}
			BodyState.RemainingPartCount = OutContext.HitBodyStateResults.Num();
			BodyState.HitCount = OutContext.HitBodyStateResults.Num();
		}
		else
		{
			TArray<FName> OperationPartIds;
			TConstArrayView<FName> UsagePartIds = Request.Skill->UsageParts.PartIds;
			if (bWeaponAttack)
			{
				if (!Request.Skill->IsWeaponClassAllowed(Unit->EquipmentSnapshot.WeaponClassId))
				{
					return ESkillExecutionFailure::UsagePartsUnavailable;
				}
				FWeaponOperationResult Operation;
				if (!FWeaponOperationResolver::Resolve(Unit->EquipmentSnapshot.WeaponOperationProfile,
					*Unit, Operation, DefinitionError))
				{
					return ESkillExecutionFailure::InvalidDefinition;
				}
				if (Operation.State == EWeaponOperationState::Unavailable)
				{
					return ESkillExecutionFailure::UsagePartsUnavailable;
				}
				OperationPartIds = MoveTemp(Operation.PartIds);
				UsagePartIds = OperationPartIds;
				OutContext.EquipmentDamageMultiplier = Unit->EquipmentSnapshot.WeaponDamageMultiplier;
				OutContext.WeaponOperationDamageMultiplier = Operation.DamageMultiplier;
				OutContext.EquipmentAccuracyModifier = Unit->EquipmentSnapshot.WeaponAccuracyModifier;
				OutContext.WeaponOperationAccuracyModifier = Operation.AccuracyModifier;
			}
			if (!CalculateBodyStateModifiers(*Unit, *Request.Skill, UsagePartIds, BodyState)
				|| (!bWeaponAttack && !Request.Skill->UsageParts.bAllowPartialUsage
					&& BodyState.RemainingPartCount != Request.Skill->UsageParts.PartIds.Num())
				|| (!bWeaponAttack && Request.Skill->UsageParts.bAllowPartialUsage
					&& BodyState.RemainingPartCount < Request.Skill->UsageParts.MinimumRemainingCount))
			{
				return ESkillExecutionFailure::UsagePartsUnavailable;
			}
			BodyState.HitCount = !bWeaponAttack && Request.Skill->UsageParts.bUseRemainingPartCountAsHitCount
				? BodyState.RemainingPartCount : 1;
			if (MimicRecord)
			{
				BodyState.HitCount = MimicRecord->HitCount;
			}
		}
		const FBattleUnitRuntime* Target = Runtime.FindUnitRuntime(Request.TargetUnitInstanceId);
		if (!Target || !Target->Definition || Target->IsDead() || Target->SlotId.Side == Unit->SlotId.Side)
		{
			return ESkillExecutionFailure::InvalidTarget;
		}
		if (!Target->Definition->ValidateDefinition(DefinitionError))
		{
			return ESkillExecutionFailure::InvalidDefinition;
		}
		const FPartRuntime* TargetPart = Target->FindPart(Request.TargetPartId);
		const FPartDefinition* TargetPartDefinition = Target->Definition->FindPartDefinition(Request.TargetPartId);
		if (!TargetPart || !TargetPartDefinition || TargetPart->State == EPartState::Severed)
		{
			return ESkillExecutionFailure::TargetPartUnavailable;
		}
		for (const FPartDefinition& DefinitionPart : Target->Definition->Parts)
		{
			const FPartRuntime* Part = Target->FindPart(DefinitionPart.PartId);
			if (!Part || Part->State == EPartState::Severed)
			{
				continue;
			}
			const ESkillTargetMode Mode = OutContext.TargetMode;
			if (Mode == ESkillTargetMode::All
				|| (Mode == ESkillTargetMode::Horizontal && DefinitionPart.HorizontalLayer == TargetPartDefinition->HorizontalLayer)
				|| ((Mode == ESkillTargetMode::Single || Mode == ESkillTargetMode::Connected)
					&& Part->PartId == Request.TargetPartId))
			{
				OutContext.TargetPartIds.Add(Part->PartId);
			}
		}
		OutContext.TargetPartIds.Sort(FNameLexicalLess());
		const bool bHasUnprotectedTarget = OutContext.TargetPartIds.ContainsByPredicate([Target](FName PartId)
		{
			return !Target->FindPart(PartId)->bProtected;
		});
		return bHasUnprotectedTarget ? ESkillExecutionFailure::None : ESkillExecutionFailure::Protected;
	}
}
namespace
{
	void ApplyActionPointDelta(FBattleUnitRuntime& Unit, const int32 Delta)
	{
		Unit.CurrentActionPoints = static_cast<int32>(FMath::Clamp<int64>(
			static_cast<int64>(Unit.CurrentActionPoints) + Delta, 0, Unit.MaxActionPoints));
	}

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

		if (StageState.CurrentActionPoints < 0 || StageState.CurrentActionPoints > Definition.MaxActionPoints)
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

	struct FAITargetCandidate
	{
		const FBattleUnitRuntime* Unit = nullptr;
		TArray<FName> PartIds;
	};

	bool FindValidAITargets(const UBattleRuntime& Runtime, const FGuid& UnitInstanceId,
		const int32 ExpectedRoundNumber, USkillDefinition* Skill, const FRecordedPlayerAttack* MimicRecord,
		TArray<FAITargetCandidate>& OutTargets, int32& OutRemainingPartCount)
	{
		OutTargets.Reset();
		OutRemainingPartCount = 0;
		for (const FBattleUnitRuntime& Target : Runtime.GetAllies())
		{
			if (!Target.Definition)
			{
				continue;
			}
			FAITargetCandidate Candidate;
			Candidate.Unit = &Target;
			for (const FPartDefinition& Part : Target.Definition->Parts)
			{
				FSkillExecutionRequest Request;
				Request.Skill = Skill;
				Request.UnitInstanceId = UnitInstanceId;
				Request.ExpectedRoundNumber = ExpectedRoundNumber;
				Request.TargetUnitInstanceId = Target.UnitInstanceId;
				Request.TargetPartId = Part.PartId;
				FSkillExecutionContext Context;
				FActionCommitResult CommitResult;
				if (ValidateSkillRequest(Runtime, Request, Context, CommitResult, MimicRecord)
					== ESkillExecutionFailure::None)
				{
					Candidate.PartIds.Add(Part.PartId);
					OutRemainingPartCount = Context.BodyStateResult.RemainingPartCount;
				}
			}
			Candidate.PartIds.Sort(FNameLexicalLess());
			if (!Candidate.PartIds.IsEmpty())
			{
				OutTargets.Add(MoveTemp(Candidate));
			}
		}
		return !OutTargets.IsEmpty();
	}

	struct FAIActionCandidate
	{
		const FAIActionDefinition* Action = nullptr;
		int32 Weight = 0;
		TArray<const FRecordedPlayerAttack*> Records;
	};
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
	UPartyEquipmentState* PartyEquipmentState = AllyParticipants[0].PartyEquipmentState;
	if (!PartyEquipmentState)
	{
		Reset();
		return false;
	}
	const FPartyInventory Inventory = PartyEquipmentState->GetInventory();
	for (const FBattleParticipantInput& Participant : AllyParticipants)
	{
		FCharacterEquipmentState CharacterState;
		FEquipmentSnapshot Snapshot;
		FString SnapshotError;
		if (!Participant.Definition || Participant.PartyEquipmentState != PartyEquipmentState || !Participant.CharacterId.IsValid()
			|| (Participant.StageState.UnitInstanceId.IsValid()
				&& Participant.StageState.UnitInstanceId != Participant.CharacterId)
			|| !PartyEquipmentState->GetCharacterState(Participant.CharacterId, CharacterState)
			|| !FEquipmentSnapshotBuilder::Build(Inventory, CharacterState, *Participant.Definition,
				Snapshot, SnapshotError)
			|| !CreateAllyRuntime(Participant.Definition, Participant.StageState, Snapshot,
				Participant.CharacterId).IsValid())
		{
			if (!SnapshotError.IsEmpty())
			{
				UE_LOG(LogProject_TAL, Error, TEXT("Equipment snapshot failed: %s"), *SnapshotError);
			}
			Reset();
			return false;
		}
	}

	for (const FBattleParticipantInput& Participant : EnemyParticipants)
	{
		if (!CreateEnemyRuntime(Participant.Definition, Participant.StageState, FEquipmentSnapshot()).IsValid())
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
	if (Phase != EBattlePhase::InProgress || RoundState.bActivationInProgress || PendingActionId.IsValid())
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

	const FGuid UnitInstanceId = RoundState.OrderedEntries[RoundState.CurrentEntryIndex].UnitInstanceId;
	if (!ensureAlwaysMsgf(CanAcceptAction() && !IsUnitDead(UnitInstanceId),
		TEXT("Round order points to a dead or unavailable unit.")))
	{
		return false;
	}
	ApplyBleedingAtActivationStart(UnitInstanceId);
	if (EvaluateBattleResult() != EBattleResult::None || IsUnitDead(UnitInstanceId))
	{
		return false;
	}

	RoundState.bActivationInProgress = true;
	RoundState.bBasicAttackUsed = false;
	FindMutableUnitRuntime(UnitInstanceId)->bIsGuarding = false;
	OutUnitInstanceId = UnitInstanceId;
	OutRoundNumber = RoundState.RoundNumber;
	return true;
}

bool UBattleRuntime::CompleteCurrentActivation(const FGuid& ExpectedUnitInstanceId, const int32 ExpectedRoundNumber)
{
	if (Phase != EBattlePhase::InProgress || PendingActionId.IsValid() || !RoundState.bActivationInProgress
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

	ExpireStatusEffects(ExpectedUnitInstanceId);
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
	return CanAcceptAction() && !PendingActionId.IsValid() && RoundState.bActivationInProgress
		&& RoundState.OrderedEntries.IsValidIndex(RoundState.CurrentEntryIndex)
		&& RoundState.OrderedEntries[RoundState.CurrentEntryIndex].UnitInstanceId == UnitInstanceId
		&& Unit && !Unit->IsDead();
}

EBattleResult UBattleRuntime::EvaluateBattleResult()
{
	if (PendingActionId.IsValid())
	{
		return EBattleResult::None;
	}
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
	if (PendingActionId.IsValid())
	{
		return false;
	}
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

	for (FBattleUnitRuntime& Unit : Allies)
	{
		Unit.bIsGuarding = false;
		FStageUnitState StageState;
		if (ensure(BuildStageUnitState(Unit.UnitInstanceId, StageState)))
		{
			CachedEndResult.AllyStates.Add(MoveTemp(StageState));
		}
		else
		{
			Result = CachedEndResult.Result = EBattleResult::Invalid;
		}
		Unit.Bleeds.Reset();
		for (FPartRuntime& Part : Unit.Parts)
		{
			Part.Fracture.RemainingActivations = 0;
		}
	}

	for (FBattleUnitRuntime& Unit : Enemies)
	{
		Unit.bIsGuarding = false;
		FStageUnitState StageState;
		if (ensure(BuildStageUnitState(Unit.UnitInstanceId, StageState)))
		{
			CachedEndResult.EnemyStates.Add(MoveTemp(StageState));
		}
		else
		{
			Result = CachedEndResult.Result = EBattleResult::Invalid;
		}
		Unit.Bleeds.Reset();
		for (FPartRuntime& Part : Unit.Parts)
		{
			Part.Fracture.RemainingActivations = 0;
		}
	}

	OutResult = CachedEndResult;
	OnBattleEnded.Broadcast(Result);
	return true;
}

void UBattleRuntime::Reset()
{
	Phase = EBattlePhase::NotStarted;
	Result = EBattleResult::None;
	CachedEndResult = FBattleEndResult();
	Allies.Reset();
	Enemies.Reset();
	RecordedPlayerAttacks.Reset();
	RoundState = FBattleRoundState();
	PendingActionId.Invalidate();
	PendingAction = FBattleActionRequest();
	RandomStream.Initialize(0);
}

FGuid UBattleRuntime::CreateAllyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
	const FEquipmentSnapshot& EquipmentSnapshot, const FGuid& CharacterId)
{
	return CreateUnitRuntime(Definition, StageState, EquipmentSnapshot, EBattleSide::Ally, Allies, CharacterId);
}

FGuid UBattleRuntime::CreateEnemyRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
	const FEquipmentSnapshot& EquipmentSnapshot)
{
	return CreateUnitRuntime(Definition, StageState, EquipmentSnapshot, EBattleSide::Enemy, Enemies);
}

FGuid UBattleRuntime::CreateUnitRuntime(UUnitDefinition* Definition, const FStageUnitState& StageState,
	const FEquipmentSnapshot& EquipmentSnapshot, const EBattleSide Side, TArray<FBattleUnitRuntime>& TargetUnits,
	const FGuid& FixedUnitInstanceId)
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

	const FGuid UnitInstanceId = FixedUnitInstanceId.IsValid() ? FixedUnitInstanceId
		: (bRestoreStageState ? StageState.UnitInstanceId : FGuid::NewGuid());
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
		: Definition->InitialActionPoints;
	Runtime.StageEntryActionPoints = Runtime.CurrentActionPoints;
	Runtime.EquipmentSnapshot = EquipmentSnapshot;
	Runtime.Parts.Reserve(Definition->Parts.Num());

	for (const FPartDefinition& DefinitionPart : Definition->Parts)
	{
		FPartRuntime& RuntimePart = Runtime.Parts.AddDefaulted_GetRef();
		RuntimePart.PartId = DefinitionPart.PartId;
		RuntimePart.bProtected = DefinitionPart.bProtectedByDefault;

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

void UBattleRuntime::GetUnitInstanceIds(const EBattleSide Side, TArray<FGuid>& OutUnitInstanceIds) const
{
	OutUnitInstanceIds.Reset();
	if (Side != EBattleSide::Ally && Side != EBattleSide::Enemy)
	{
		return;
	}
	const TArray<FBattleUnitRuntime>& Units = Side == EBattleSide::Ally ? Allies : Enemies;
	OutUnitInstanceIds.Reserve(Units.Num());
	for (const FBattleUnitRuntime& Unit : Units)
	{
		OutUnitInstanceIds.Add(Unit.UnitInstanceId);
	}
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

	const bool bWasDead = Unit->IsDead();
	Unit->CurrentTotalHP = static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(Unit->CurrentTotalHP) + Delta, 0, Unit->Definition->MaxTotalHP));
	if (Unit->IsDead())
	{
		Unit->bIsGuarding = false;
	}
	RemoveDeadUnitsFromRound();
	if (!bWasDead && Unit->IsDead())
	{
		OnUnitDied.Broadcast(UnitInstanceId);
	}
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

	const bool bWasDead = Unit->IsDead();
	Part->CurrentHP = static_cast<int32>(FMath::Clamp<int64>(
		static_cast<int64>(Part->CurrentHP) + Delta, 0, DefinitionPart->MaxHP));
	if (Unit->IsDead())
	{
		Unit->bIsGuarding = false;
	}
	RemoveDeadUnitsFromRound();
	if (!bWasDead && Unit->IsDead())
	{
		OnUnitDied.Broadcast(UnitInstanceId);
	}
	return true;
}

void UBattleRuntime::ApplyDirectDamage(const FDirectDamageResult& Damage, const bool bAccumulatesType,
	const int32 TypeAccumulationAfterDamage, FPartStateTransitionResult& OutTransition)
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(Damage.TargetUnitInstanceId);
	const FPartRuntime* Part = Unit ? Unit->FindPart(Damage.TargetPartId) : nullptr;
	check(Part);
	const int32 PartHPBeforeDirectDamage = Part->CurrentHP;
	if (Damage.FinalDamage > 0)
	{
		OnDamageReported.Broadcast(Damage.TargetUnitInstanceId, Damage.TargetPartId, Damage.FinalDamage, EBattleDamageKind::Direct);
	}
	OnUnitHit.Broadcast(Damage.TargetUnitInstanceId, Damage.TargetPartId);
	verify(ChangePartHP(Damage.TargetUnitInstanceId, Damage.TargetPartId, -Damage.FinalDamage));
	verify(ChangeTotalHP(Damage.TargetUnitInstanceId, -Damage.FinalDamage));
	if (bAccumulatesType)
	{
		verify(SetPartTypeAccumulation(Damage.TargetUnitInstanceId, Damage.TargetPartId,
			Damage.AttackType, TypeAccumulationAfterDamage));
	}
	EvaluatePartStateAfterDirectDamage(Damage.TargetUnitInstanceId, Damage.TargetPartId,
		PartHPBeforeDirectDamage, OutTransition);
}

void UBattleRuntime::EvaluatePartStateAfterDirectDamage(const FGuid& UnitInstanceId, const FName PartId,
	const int32 PartHPBeforeDirectDamage, FPartStateTransitionResult& OutTransition)
{
	OutTransition = FPartStateTransitionResult();
	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	FPartRuntime* Part = Unit ? Unit->Parts.FindByPredicate([PartId](const FPartRuntime& Candidate)
	{
		return Candidate.PartId == PartId;
	}) : nullptr;
	const FPartDefinition* DefinitionPart = Unit && Unit->Definition
		? Unit->Definition->FindPartDefinition(PartId)
		: nullptr;
	const FPartTypeDefinition* BluntDefinition = DefinitionPart
		? DefinitionPart->AttackTypes.Find(EAttackType::Blunt)
		: nullptr;
	const FPartTypeDefinition* SlashDefinition = DefinitionPart
		? DefinitionPart->AttackTypes.Find(EAttackType::Slash)
		: nullptr;
	const int32* BluntAccumulation = Part ? Part->TypeAccumulations.Find(EAttackType::Blunt) : nullptr;
	const int32* SlashAccumulation = Part ? Part->TypeAccumulations.Find(EAttackType::Slash) : nullptr;
	check(Part && BluntDefinition && SlashDefinition && BluntAccumulation && SlashAccumulation);

	FPartStateTransitionInput Input;
	Input.PreviousState = Part->State;
	Input.CurrentHP = Part->CurrentHP;
	Input.BluntAccumulation = *BluntAccumulation;
	Input.SlashAccumulation = *SlashAccumulation;
	Input.BluntDefinition = *BluntDefinition;
	Input.SlashDefinition = *SlashDefinition;

	OutTransition.TargetUnitInstanceId = UnitInstanceId;
	OutTransition.TargetPartId = PartId;
	OutTransition.PreviousState = Part->State;
	OutTransition.FinalState = FPartStateResolver::Resolve(Input);
	OutTransition.bTransitioned = OutTransition.FinalState != OutTransition.PreviousState;
	OutTransition.PartHPBeforeDirectDamage = PartHPBeforeDirectDamage;
	OutTransition.PartHPAfterDirectDamage = Part->CurrentHP;
	if (!OutTransition.bTransitioned)
	{
		return;
	}
	if (OutTransition.FinalState != EPartState::Severed)
	{
		verify(SetPartState(UnitInstanceId, PartId, OutTransition.FinalState));
		return;
	}
	OutTransition.SeveringAdditionalHPDamage = ApplySevering(UnitInstanceId, PartId);

	for (const FName DependentPartId : DefinitionPart->SeveredDependentPartIds)
	{
		FPartRuntime* DependentPart = Unit->Parts.FindByPredicate([DependentPartId](const FPartRuntime& Candidate)
		{
			return Candidate.PartId == DependentPartId;
		});
		if (!DependentPart || DependentPart->State == EPartState::Severed)
		{
			continue;
		}

		ApplySevering(UnitInstanceId, DependentPartId);
		OutTransition.SeveredDependentPartIds.Add(DependentPartId);
	}
}

int32 UBattleRuntime::ApplySevering(const FGuid& UnitInstanceId, const FName PartId)
{
	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	FPartRuntime* Part = Unit ? Unit->Parts.FindByPredicate([PartId](const FPartRuntime& Candidate)
	{
		return Candidate.PartId == PartId;
	}) : nullptr;
	check(Part);

	const int32 RemainingHP = Part->CurrentHP;
	if (RemainingHP > 0)
	{
		OnDamageReported.Broadcast(UnitInstanceId, PartId, RemainingHP, EBattleDamageKind::Severing);
	}
	verify(SetPartState(UnitInstanceId, PartId, EPartState::Severed));
	if (RemainingHP > 0)
	{
		verify(ChangePartHP(UnitInstanceId, PartId, -RemainingHP));
		verify(ChangeTotalHP(UnitInstanceId, -RemainingHP));
	}
	return RemainingHP;
}

void UBattleRuntime::ApplyStatusEffects(const FGuid& UnitInstanceId,
	const TArray<FStatusEffectApplyResult>& Effects)
{
	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	check(Unit);
	for (const FStatusEffectApplyResult& Effect : Effects)
	{
		if (Effect.bFractureApplied)
		{
			FPartRuntime* Part = Unit->Parts.FindByPredicate([&Effect](const FPartRuntime& Candidate)
			{
				return Candidate.PartId == Effect.SourcePartId;
			});
			check(Part);
			Part->Fracture.RemainingActivations = 2;
		}
		if (Effect.bBleedingApplied)
		{
			FBleedRuntime* Bleed = Unit->Bleeds.FindByPredicate([&Effect](const FBleedRuntime& Candidate)
			{
				return Candidate.SourcePartId == Effect.SourcePartId;
			});
			if (!Bleed)
			{
				Bleed = &Unit->Bleeds.AddDefaulted_GetRef();
				Bleed->SourcePartId = Effect.SourcePartId;
			}
			Bleed->RemainingActivations = 3;
		}
	}
}

void UBattleRuntime::ApplyBleedingAtActivationStart(const FGuid& UnitInstanceId)
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	check(Unit && Unit->Definition);
	for (const FBleedRuntime& Bleed : Unit->Bleeds)
	{
		const FPartDefinition* Source = Unit->Definition->FindPartDefinition(Bleed.SourcePartId);
		check(Source);
		const int32 Damage = static_cast<int32>((static_cast<int64>(Source->MaxHP) * 3 + 99) / 100);
		if (Damage > 0 && Unit->CurrentTotalHP > 0)
		{
			OnDamageReported.Broadcast(UnitInstanceId, Bleed.SourcePartId, Damage, EBattleDamageKind::Bleeding);
		}
		verify(ChangeTotalHP(UnitInstanceId, -Damage));
	}
}

void UBattleRuntime::ExpireStatusEffects(const FGuid& UnitInstanceId)
{
	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	check(Unit);
	for (FPartRuntime& Part : Unit->Parts)
	{
		Part.Fracture.RemainingActivations = FMath::Max(0, Part.Fracture.RemainingActivations - 1);
	}
	for (FBleedRuntime& Bleed : Unit->Bleeds)
	{
		--Bleed.RemainingActivations;
	}
	Unit->Bleeds.RemoveAll([](const FBleedRuntime& Bleed)
	{
		return Bleed.RemainingActivations <= 0;
	});
}

bool UBattleRuntime::ApplySecondaryDamage(const FGuid& UnitInstanceId,
	const TArray<FSecondaryDamageAllocation>& Allocations, TArray<FSecondaryDamageResult>& OutResults)
{
	OutResults.Reset();
	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!CanAcceptAction() || !Unit || !Unit->Definition)
	{
		return false;
	}

	TSet<FName> ReceiverIds;
	for (const FSecondaryDamageAllocation& Allocation : Allocations)
	{
		const FPartRuntime* Part = Unit->FindPart(Allocation.ReceiverPartId);
		if (!Unit->Definition->FindPartDefinition(Allocation.StartingPartId)
			|| !Part || Part->State == EPartState::Severed
			|| Allocation.ReceiverPartId.IsNone() || ReceiverIds.Contains(Allocation.ReceiverPartId)
			|| Allocation.AllocatedDamage < 0
			|| (Allocation.DamageType != ESecondaryDamageType::Connected
				&& Allocation.DamageType != ESecondaryDamageType::DisabledDispersion
				&& Allocation.DamageType != ESecondaryDamageType::DamagedDispersion))
		{
			return false;
		}
		ReceiverIds.Add(Allocation.ReceiverPartId);
	}

	OutResults.Reserve(Allocations.Num());
	for (const FSecondaryDamageAllocation& Allocation : Allocations)
	{
		const FPartRuntime* Part = Unit->FindPart(Allocation.ReceiverPartId);
		FSecondaryDamageResult& DamageResult = OutResults.AddDefaulted_GetRef();
		DamageResult.StartingPartId = Allocation.StartingPartId;
		DamageResult.ReceiverPartId = Allocation.ReceiverPartId;
		DamageResult.DamageType = Allocation.DamageType;
		DamageResult.bProtected = Part->bProtected;
		DamageResult.AllocatedDamage = Part->bProtected ? 0 : Allocation.AllocatedDamage;
		DamageResult.AppliedDamage = FMath::Min(DamageResult.AllocatedDamage, Part->CurrentHP);
		if (DamageResult.AppliedDamage > 0)
		{
			const EBattleDamageKind Kind = Allocation.DamageType == ESecondaryDamageType::Connected
				? EBattleDamageKind::Connected : Allocation.DamageType == ESecondaryDamageType::DisabledDispersion
				? EBattleDamageKind::DisabledDispersion : EBattleDamageKind::DamagedDispersion;
			OnDamageReported.Broadcast(UnitInstanceId, Allocation.ReceiverPartId, DamageResult.AppliedDamage, Kind);
			OnUnitHit.Broadcast(UnitInstanceId, Allocation.ReceiverPartId);
			verify(ChangePartHP(UnitInstanceId, Allocation.ReceiverPartId, -DamageResult.AppliedDamage));
			verify(ChangeTotalHP(UnitInstanceId, -DamageResult.AppliedDamage));
			if (Part->CurrentHP == 0 && Part->State == EPartState::Normal)
			{
				verify(SetPartState(UnitInstanceId, Allocation.ReceiverPartId, EPartState::Disabled));
			}
		}
	}
	return true;
}

bool UBattleRuntime::SetPartProtected(const FGuid& UnitInstanceId, const FName PartId, const bool bProtected)
{
	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	FPartRuntime* Part = Unit ? Unit->Parts.FindByPredicate([PartId](const FPartRuntime& Candidate)
	{
		return Candidate.PartId == PartId;
	}) : nullptr;
	if (!CanAcceptAction() || !Part)
	{
		return false;
	}
	Part->bProtected = bProtected;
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

	const EPartState PreviousState = Part->State;
	Part->State = State;
	if (State == EPartState::Severed && Unit->Definition->Guard.PartId == PartId)
	{
		Unit->bIsGuarding = false;
	}
	if (PreviousState != State)
	{
		OnPartStateChanged.Broadcast(UnitInstanceId, PartId, State);
	}
	return true;
}

bool UBattleRuntime::GetGuardReduction(const FGuid& UnitInstanceId, float& OutReduction) const
{
	OutReduction = 0.0f;
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	if (!Unit || !Unit->Definition)
	{
		return false;
	}
	if (!Unit->bIsGuarding || Unit->IsDead() || Unit->Definition->Guard.PartId.IsNone())
	{
		return true;
	}
	const FPartRuntime* Part = Unit->FindPart(Unit->Definition->Guard.PartId);
	if (!Part)
	{
		return false;
	}
	float Multiplier;
	switch (Part->State)
	{
	case EPartState::Normal: Multiplier = 1.0f; break;
	case EPartState::Disabled: Multiplier = 0.7f; break;
	case EPartState::Damaged: Multiplier = 0.4f; break;
	case EPartState::Severed: return true;
	default: return false;
	}
	OutReduction = Unit->Definition->Guard.BaseDamageReduction * Multiplier;
	return true;
}

bool UBattleRuntime::ChangeActionPoints(const FGuid& UnitInstanceId, const int32 Delta)
{
	if (!CanAcceptAction() || PendingActionId.IsValid())
	{
		return false;
	}

	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(UnitInstanceId);
	if (!Unit || !Unit->Definition || !Unit->Definition->bUsesActionPoints)
	{
		return false;
	}

	ApplyActionPointDelta(*Unit, Delta);
	return true;
}

EBattleActionFailure UBattleRuntime::CanExecuteAction(const FBattleActionRequest& Request) const
{
	if (!CanAcceptAction())
	{
		return EBattleActionFailure::BattleUnavailable;
	}
	if (PendingActionId.IsValid())
	{
		return EBattleActionFailure::ActionInProgress;
	}
	if (!Request.UnitInstanceId.IsValid() || Request.ExpectedRoundNumber <= 0
		|| Request.Type > EBattleActionType::EndActivation || Request.ActionPointCost < 0
		|| (Request.Type != EBattleActionType::Skill && (Request.ActionPointCost != 0 || Request.bEndsActivation)))
	{
		return EBattleActionFailure::InvalidRequest;
	}
	const FBattleUnitRuntime* Unit = FindUnitRuntime(Request.UnitInstanceId);
	if (!Unit || !Unit->Definition || Unit->IsDead())
	{
		return EBattleActionFailure::UnitUnavailable;
	}
	if (Request.ExpectedRoundNumber != RoundState.RoundNumber || !CanUnitAct(Request.UnitInstanceId))
	{
		return EBattleActionFailure::InvalidActivation;
	}
	if (Request.Type == EBattleActionType::BasicAttack && RoundState.bBasicAttackUsed)
	{
		return EBattleActionFailure::BasicAttackAlreadyUsed;
	}
	if (Request.Type == EBattleActionType::Guard)
	{
		const FPartRuntime* Part = Unit->FindPart(Unit->Definition->Guard.PartId);
		if (Unit->Definition->Guard.PartId.IsNone() || !Part || Part->State == EPartState::Severed)
		{
			return EBattleActionFailure::GuardUnavailable;
		}
	}
	const int32 Cost = Request.Type == EBattleActionType::Guard ? 1 : Request.ActionPointCost;
	if (Unit->Definition->bUsesActionPoints && Unit->CurrentActionPoints < Cost)
	{
		return EBattleActionFailure::InsufficientActionPoints;
	}
	return EBattleActionFailure::None;
}

EBattleActionFailure UBattleRuntime::PrepareValidatedAction(const FBattleActionRequest& Request, FGuid& OutActionId)
{
	OutActionId.Invalidate();
	const EBattleActionFailure Failure = CanExecuteAction(Request);
	if (Failure == EBattleActionFailure::None)
	{
		PendingAction = Request;
		PendingActionId = FGuid::NewGuid();
		OutActionId = PendingActionId;
	}
	return Failure;
}

EBattleActionFailure UBattleRuntime::PrepareAction(const FBattleActionRequest& Request, FGuid& OutActionId,
	FGuid TargetUnitInstanceId, FName TargetPartId)
{
	OutActionId.Invalidate();
	if (Request.Type != EBattleActionType::BasicAttack && Request.Type != EBattleActionType::Skill)
	{
		return EBattleActionFailure::InvalidRequest;
	}
	const EBattleActionFailure Failure = PrepareValidatedAction(Request, OutActionId);
	if (Failure == EBattleActionFailure::None)
	{
		OnActionPrepared.Broadcast(Request.UnitInstanceId, TargetUnitInstanceId, TargetPartId);
	}
	return Failure;
}

bool UBattleRuntime::ExecuteBasicAction(const FBattleActionRequest& Request, FActionCommitResult& OutResult)
{
	OutResult = FActionCommitResult();
	if (Request.Type != EBattleActionType::Guard && Request.Type != EBattleActionType::Wait
		&& Request.Type != EBattleActionType::EndActivation)
	{
		OutResult.Failure = EBattleActionFailure::InvalidRequest;
		return false;
	}
	FGuid ActionId;
	OutResult.Failure = PrepareValidatedAction(Request, ActionId);
	return OutResult.Failure == EBattleActionFailure::None && CommitPreparedAction(ActionId, OutResult);
}

ESkillExecutionFailure UBattleRuntime::BuildSkillExecutionPlan(const FSkillExecutionRequest& Request,
	FSkillExecutionContext& OutContext, FActionCommitResult& OutCommitResult,
	const FRecordedPlayerAttack* MimicRecord) const
{
	const ESkillExecutionFailure Failure = ValidateSkillRequest(*this, Request, OutContext, OutCommitResult, MimicRecord);
	if (Failure != ESkillExecutionFailure::None)
	{
		return Failure;
	}

	// 대상 하나만 복사하고 기존 적용 함수를 그대로 실행하여 검증과 실제 절단/Guard 규칙을 일치시킨다.
	// 차례와 행동은 복사하지 않는다. 검증 객체는 준비/정산/승패 평가를 호출하지 않는다.
	TStrongObjectPtr<UBattleRuntime> Preview(NewObject<UBattleRuntime>());
	Preview->Phase = EBattlePhase::InProgress;
	Preview->Enemies.Add(*FindUnitRuntime(Request.TargetUnitInstanceId));
	OutContext.RandomAfterExecution = RandomStream;
	const FBattleUnitRuntime* Actor = FindUnitRuntime(Request.UnitInstanceId);
	const FBattleUnitRuntime* Target = Preview->FindUnitRuntime(Request.TargetUnitInstanceId);
	for (int32 HitIndex = 0; HitIndex < OutContext.BodyStateResult.HitCount; ++HitIndex)
	{
		for (const FName PartId : OutContext.TargetPartIds)
		{
			FPlannedDirectTarget& Planned = OutContext.DirectTargets.AddDefaulted_GetRef();
			FSkillDirectTargetResult& TargetResult = Planned.Result;
			TargetResult.HitIndex = HitIndex;
			TargetResult.TargetUnitInstanceId = Request.TargetUnitInstanceId;
			TargetResult.TargetPartId = PartId;
			const FPartRuntime* Part = Target->FindPart(PartId);
			if (Target->IsDead())
			{
				TargetResult.Outcome = ESkillTargetOutcome::UnitDead;
				TargetResult.Stages.Add(ESkillExecutionStage::StatusEffectCalculated);
				continue;
			}
			if (Part->State == EPartState::Severed)
			{
				TargetResult.Outcome = ESkillTargetOutcome::Severed;
				TargetResult.Stages.Add(ESkillExecutionStage::StatusEffectCalculated);
				continue;
			}
			if (Part->bProtected)
			{
				TargetResult.Outcome = ESkillTargetOutcome::Protected;
				TargetResult.Stages.Add(ESkillExecutionStage::StatusEffectCalculated);
				continue;
			}

			const FPartDefinition* Definition = Target->Definition->FindPartDefinition(PartId);
			float Defense;
			float TypeMultiplier;
			float GuardReduction;
			if (!Target->Definition->GetPartBaseDefense(PartId, Defense)
				|| !Target->Definition->GetPartDamageMultiplier(PartId, OutContext.AttackType, TypeMultiplier)
				|| !Preview->GetGuardReduction(Request.TargetUnitInstanceId, GuardReduction))
			{
				return ESkillExecutionFailure::InvalidDefinition;
			}
			FDirectDamageInput Input;
			Input.SkillDamage = OutContext.BaseDamage;
			Input.EquipmentModifier = OutContext.EquipmentDamageMultiplier;
			Input.WeaponOperationModifier = OutContext.WeaponOperationDamageMultiplier;
			Input.BodyStateModifier = OutContext.bUnarmed ? 1.0
				: OutContext.BodyStateResult.DamageMultiplier;
			Input.EffectiveDefense = OutContext.bUnarmed ? 0.0
				: Defense + Target->EquipmentSnapshot.ArmorDefenseModifiers.FindRef(PartId);
			Input.AttackTypeMultiplier = OutContext.bUnarmed ? 1.0 : TypeMultiplier;
			Input.GuardReduction = OutContext.bUnarmed ? 0.0 : GuardReduction;
			Input.TargetUnitInstanceId = Request.TargetUnitInstanceId;
			Input.TargetPartId = PartId;
			Input.AttackType = OutContext.AttackType;
			FDirectDamageResult Damage;
			if (!FBattleDamageCalculator::CalculateDirectDamage(Input, Damage))
			{
				return ESkillExecutionFailure::InvalidRequest;
			}
			const FPartTypeDefinition* TypeDefinition = Definition->AttackTypes.Find(OutContext.AttackType);
			const int32* Accumulation = Part->TypeAccumulations.Find(OutContext.AttackType);
			if (!TypeDefinition || !Accumulation)
			{
				return ESkillExecutionFailure::InvalidDefinition;
			}
			Planned.bAccumulatesDamageType = TypeDefinition->bCanDestroy;
			if (Planned.bAccumulatesDamageType)
			{
				const int64 AfterDamage = static_cast<int64>(*Accumulation) + Damage.FinalDamage;
				if (AfterDamage > MAX_int32)
				{
					return ESkillExecutionFailure::InvalidRequest;
				}
				Planned.TypeAccumulationAfterDamage = static_cast<int32>(AfterDamage);
			}

			FHitCheckInput HitInput;
			HitInput.Accuracy = Actor->Definition->Accuracy;
			HitInput.SkillModifier = OutContext.HitChanceModifier;
			HitInput.WeaponModifier = OutContext.EquipmentAccuracyModifier
				+ OutContext.WeaponOperationAccuracyModifier;
			HitInput.PartStateModifier = OutContext.bUnarmed
				? OutContext.HitBodyStateResults[HitIndex].AccuracyModifier
				: OutContext.BodyStateResult.AccuracyModifier;
			HitInput.Evasion = Target->Definition->EvasionRate;
			// 라운드 순서 Roll이 아닌 기본 속도를 쓴다.
			HitInput.TargetSpeed = Target->Definition->Speed;
			HitInput.PartEvasionModifier = Definition->PartEvasionModifier;
			HitInput.ConditionalAccuracyBonus = Request.ConditionalAccuracyBonus;
			HitInput.bAlwaysHits = OutContext.bAlwaysHits;
			TargetResult.HitCheckResult = ResolveDirectHit(HitInput, Request.TargetUnitInstanceId, PartId,
				OutContext.RandomAfterExecution);
			TargetResult.Stages.Add(ESkillExecutionStage::HitCalculated);
			TargetResult.Outcome = TargetResult.HitCheckResult.bHit ? ESkillTargetOutcome::Hit : ESkillTargetOutcome::Miss;
			if (!TargetResult.HitCheckResult.bHit)
			{
				TargetResult.Stages.Add(ESkillExecutionStage::StatusEffectCalculated);
				continue;
			}
			const EPartState StateBeforeHit = Part->State;
			TargetResult.DirectDamageResult = Damage;
			Preview->ApplyDirectDamage(Damage, Planned.bAccumulatesDamageType,
				Planned.TypeAccumulationAfterDamage, TargetResult.PartStateTransitionResult);
			TargetResult.Stages.Add(ESkillExecutionStage::DamageCalculated);
			TargetResult.Stages.Add(ESkillExecutionStage::PartStateCalculated);
			if (TargetResult.PartStateTransitionResult.bTransitioned
				&& TargetResult.PartStateTransitionResult.FinalState == EPartState::Severed)
			{
				TArray<FName> SeveredPartIds = {PartId};
				SeveredPartIds.Append(TargetResult.PartStateTransitionResult.SeveredDependentPartIds);
				for (const FName SeveredPartId : SeveredPartIds)
				{
					FStatusEffectApplyResult& Effect = TargetResult.StatusEffectResults.AddDefaulted_GetRef();
					Effect.SourcePartId = SeveredPartId;
					Effect.bBleedingApplied = Target->Definition->bCanBleed;
				}
			}
			else
			{
				FStatusEffectApplyResult& Effect = TargetResult.StatusEffectResults.AddDefaulted_GetRef();
				Effect.SourcePartId = PartId;
				if (OutContext.AttackType == EAttackType::Blunt)
				{
					Effect.bFractureRolled = true;
					Effect.FractureRoll = OutContext.RandomAfterExecution.FRand();
					Effect.bFractureApplied = Effect.FractureRoll < OutContext.FractureChance;
				}
				if (OutContext.AttackType == EAttackType::Slash && Target->Definition->bCanBleed)
				{
					Effect.bBleedingRolled = true;
					Effect.BleedingRoll = OutContext.RandomAfterExecution.FRand();
					Effect.bBleedingApplied = Effect.BleedingRoll < OutContext.BleedingChance;
				}
			}
			Preview->ApplyStatusEffects(Request.TargetUnitInstanceId, TargetResult.StatusEffectResults);
			TargetResult.Stages.Add(ESkillExecutionStage::StatusEffectCalculated);
			// 같은 수신 부위도 Connected와 상태 분산을 별도 배열로 순서대로 정산한다.
			for (const bool bDispersion : {false, true})
			{
				if (Target->FindPart(PartId)->State == EPartState::Severed
					|| (bDispersion ? StateBeforeHit != EPartState::Disabled && StateBeforeHit != EPartState::Damaged
						: OutContext.TargetMode != ESkillTargetMode::Connected))
				{
					continue;
				}
				FSecondaryDamageInput SecondaryInput;
				SecondaryInput.StartingPartId = PartId;
				SecondaryInput.FinalDirectDamage = TargetResult.DirectDamageResult.FinalDamage;
				SecondaryInput.ConnectionCoefficient = bDispersion
					? (StateBeforeHit == EPartState::Damaged ? 0.75 : 0.2) : Definition->ConnectionCoefficient;
				SecondaryInput.DamageType = bDispersion
					? (StateBeforeHit == EPartState::Damaged ? ESecondaryDamageType::DamagedDispersion
						: ESecondaryDamageType::DisabledDispersion) : ESecondaryDamageType::Connected;
				for (const FName ReceiverPartId : Definition->ConnectedPartIds)
				{
					const FPartRuntime* ReceiverPart = Target->FindPart(ReceiverPartId);
					if (ReceiverPart && ReceiverPart->State != EPartState::Severed)
					{
						SecondaryInput.ReceiverPartIds.Add(ReceiverPartId);
					}
				}
				SecondaryInput.ReceiverPartIds.Sort(FNameLexicalLess());
				TArray<FSecondaryDamageAllocation>& Allocations = bDispersion
					? Planned.DispersionAllocations : Planned.SecondaryAllocations;
				TArray<FSecondaryDamageResult> SecondaryResults;
				if (!FBattleDamageCalculator::CalculateSecondaryDamage(SecondaryInput, Allocations)
					|| !Preview->ApplySecondaryDamage(Request.TargetUnitInstanceId,
						Allocations, SecondaryResults))
				{
					return ESkillExecutionFailure::InvalidRequest;
				}
			}
		}
	}
	return ESkillExecutionFailure::None;
}

ESkillExecutionFailure UBattleRuntime::CanExecuteSkill(const FSkillExecutionRequest& Request) const
{
	EBattleActionFailure ActionFailure;
	return QuerySkillAvailability(Request, ActionFailure);
}

ESkillExecutionFailure UBattleRuntime::QuerySkillAvailability(const FSkillExecutionRequest& Request,
	EBattleActionFailure& OutActionFailure) const
{
	FSkillExecutionContext Context;
	FActionCommitResult CommitResult;
	const ESkillExecutionFailure Failure = BuildSkillExecutionPlan(Request, Context, CommitResult);
	OutActionFailure = CommitResult.Failure;
	return Failure;
}

bool UBattleRuntime::GetSkillAttackType(const FGuid& UnitInstanceId, const USkillDefinition* Skill,
	EAttackType& OutType, const FRecordedPlayerAttack* MimicRecord) const
{
	OutType = EAttackType::Blunt;
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	FString Error;
	if (!Unit || !Unit->Definition || !Skill || !Skill->ValidateDefinition(Error)
		|| (MimicRecord && (!MimicRecord->Definition || !IsValidAttackType(MimicRecord->AttackType))))
	{
		return false;
	}
	if (!MimicRecord && Unit->Definition->AIActionOptions.ContainsByPredicate([Skill](const FAIActionDefinition& Action)
		{ return Action.Skill == Skill && Action.Source == EAIActionSource::Mimic; }))
	{
		return false;
	}
	OutType = ResolveAttackType(*Unit, *Skill, MimicRecord);
	return true;
}

bool UBattleRuntime::ExecuteSkill(const FSkillExecutionRequest& Request, FSkillExecutionResult& OutResult)
{
	return ExecuteSkillInternal(Request, OutResult, nullptr);
}

bool UBattleRuntime::ExecuteMimickedSkill(const FSkillExecutionRequest& Request,
	const FRecordedPlayerAttack& Record, FSkillExecutionResult& OutResult)
{
	return ExecuteSkillInternal(Request, OutResult, &Record);
}

bool UBattleRuntime::ExecuteSkillInternal(const FSkillExecutionRequest& Request,
	FSkillExecutionResult& OutResult, const FRecordedPlayerAttack* MimicRecord)
{
	OutResult = FSkillExecutionResult();
	FSkillExecutionContext Context;
	OutResult.Failure = BuildSkillExecutionPlan(Request, Context, OutResult.CommitResult, MimicRecord);
	if (OutResult.Failure != ESkillExecutionFailure::None)
	{
		return false;
	}
	OutResult.Skill = Request.Skill;
	OutResult.SkillId = Request.Skill->SkillId;
	OutResult.TargetUnitInstanceId = Request.TargetUnitInstanceId;
	OutResult.TargetPartId = Request.TargetPartId;
	OutResult.BodyStateResult = Context.BodyStateResult;
	OutResult.Stages.Add(ESkillExecutionStage::DefinitionValidated);
	FGuid ActionId;
	OutResult.CommitResult.Failure = PrepareAction(Context.ActionRequest, ActionId,
		Request.TargetUnitInstanceId, Request.TargetPartId);
	if (OutResult.CommitResult.Failure != EBattleActionFailure::None)
	{
		OutResult.Failure = ESkillExecutionFailure::ActionRejected;
		return false;
	}
	OutResult.Stages.Add(ESkillExecutionStage::ActionPrepared);
	for (const FPlannedDirectTarget& Planned : Context.DirectTargets)
	{
		FSkillDirectTargetResult& TargetResult = OutResult.DirectResults.Add_GetRef(Planned.Result);
		if (TargetResult.Outcome == ESkillTargetOutcome::Hit)
		{
			ApplyDirectDamage(TargetResult.DirectDamageResult, Planned.bAccumulatesDamageType,
				Planned.TypeAccumulationAfterDamage, TargetResult.PartStateTransitionResult);
			ApplyStatusEffects(Request.TargetUnitInstanceId, TargetResult.StatusEffectResults);
			TArray<FSecondaryDamageResult> SecondaryResults;
			verify(ApplySecondaryDamage(Request.TargetUnitInstanceId, Planned.SecondaryAllocations, SecondaryResults));
			OutResult.SecondaryResults.Append(SecondaryResults);
			verify(ApplySecondaryDamage(Request.TargetUnitInstanceId, Planned.DispersionAllocations, SecondaryResults));
			OutResult.SecondaryResults.Append(SecondaryResults);
		}
		else if (TargetResult.Outcome == ESkillTargetOutcome::Miss)
		{
			OnDamageReported.Broadcast(TargetResult.TargetUnitInstanceId, TargetResult.TargetPartId, 0, EBattleDamageKind::Miss);
		}
		OutResult.Stages.Append(TargetResult.Stages);
	}
	RandomStream = Context.RandomAfterExecution;
	if (Context.TargetMode == ESkillTargetMode::Single || Context.TargetMode == ESkillTargetMode::Connected)
	{
		const FSkillDirectTargetResult& Origin = OutResult.DirectResults[0];
		OutResult.HitCheckResult = Origin.HitCheckResult;
		OutResult.DirectDamageResult = Origin.DirectDamageResult;
		OutResult.PartStateTransitionResult = Origin.PartStateTransitionResult;
	}
	if (!CommitPreparedAction(ActionId, OutResult.CommitResult))
	{
		OutResult.Failure = ESkillExecutionFailure::ActionRejected;
		return false;
	}
	OutResult.bEffectsCalculated = true;
	OutResult.Stages.Add(ESkillExecutionStage::ActionCommitted);
	const FBattleUnitRuntime* Actor = FindUnitRuntime(Request.UnitInstanceId);
	if (!MimicRecord && Actor && Actor->SlotId.Side == EBattleSide::Ally)
	{
		RecordPlayerAttack(Request.Skill, Context);
	}
	return true;
}

bool UBattleRuntime::RunEnemyActivation(const FGuid& UnitInstanceId, const int32 ExpectedRoundNumber,
	FAIActionDecision& OutDecision)
{
	OutDecision = FAIActionDecision();
	OutDecision.UnitInstanceId = UnitInstanceId;
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	FBattleActionRequest WaitRequest;
	WaitRequest.UnitInstanceId = UnitInstanceId;
	WaitRequest.ExpectedRoundNumber = ExpectedRoundNumber;
	WaitRequest.Type = EBattleActionType::Wait;
	if (!Unit || !Unit->Definition || Unit->SlotId.Side != EBattleSide::Enemy
		|| Unit->Definition->bUsesActionPoints || CanExecuteAction(WaitRequest) != EBattleActionFailure::None)
	{
		return false;
	}

	TArray<FAIActionCandidate> Candidates;
	int64 TotalWeight = 0;
	for (const FAIActionDefinition& Action : Unit->Definition->AIActionOptions)
	{
		if (!Action.Skill)
		{
			continue;
		}

		FAIActionCandidate Candidate;
		Candidate.Action = &Action;
		int32 RemainingPartCount = 0;
		TArray<FAITargetCandidate> ValidTargets;
		if (Action.Source == EAIActionSource::Mimic)
		{
			for (const FRecordedPlayerAttack& Record : RecordedPlayerAttacks)
			{
				if (FindValidAITargets(*this, UnitInstanceId, ExpectedRoundNumber, Action.Skill,
					&Record, ValidTargets, RemainingPartCount))
				{
					Candidate.Records.Add(&Record);
				}
			}
			if (Candidate.Records.IsEmpty())
			{
				continue;
			}
		}
		else if (Action.Source != EAIActionSource::OwnSkill
			|| !FindValidAITargets(*this, UnitInstanceId, ExpectedRoundNumber, Action.Skill,
				nullptr, ValidTargets, RemainingPartCount))
		{
			continue;
		}
		const int32* OverrideWeight = Action.RemainingUsagePartCountWeights.Find(RemainingPartCount);
		Candidate.Weight = OverrideWeight ? *OverrideWeight : Action.Weight;
		if (Candidate.Weight <= 0)
		{
			continue;
		}
		if (TotalWeight > static_cast<int64>(MAX_int32) - Candidate.Weight)
		{
			WaitRequest.Type = EBattleActionType::EndActivation;
			ExecuteBasicAction(WaitRequest, OutDecision.BasicActionResult);
			return false;
		}
		TotalWeight += Candidate.Weight;
		Candidates.Add(MoveTemp(Candidate));
	}

	if (Candidates.IsEmpty())
	{
		OutDecision.bWaited = true;
		return ExecuteBasicAction(WaitRequest, OutDecision.BasicActionResult);
	}
	OutDecision.ActionRoll = RandomStream.RandRange(1, static_cast<int32>(TotalWeight));
	int32 RemainingRoll = OutDecision.ActionRoll;
	const FAIActionCandidate* Selected = nullptr;
	for (const FAIActionCandidate& Candidate : Candidates)
	{
		RemainingRoll -= Candidate.Weight;
		if (RemainingRoll <= 0)
		{
			Selected = &Candidate;
			break;
		}
	}
	check(Selected && Selected->Action && Selected->Action->Skill);
	OutDecision.Source = Selected->Action->Source;
	OutDecision.Skill = Selected->Action->Skill;

	const FRecordedPlayerAttack* MimicRecord = nullptr;
	if (Selected->Action->Source == EAIActionSource::Mimic)
	{
		OutDecision.MimicRecordRoll = RandomStream.RandRange(0, Selected->Records.Num() - 1);
		MimicRecord = Selected->Records[OutDecision.MimicRecordRoll];
		OutDecision.MimickedDefinition = MimicRecord->Definition;
	}

	TArray<FAITargetCandidate> ValidTargets;
	int32 RemainingPartCount = 0;
	if (!FindValidAITargets(*this, UnitInstanceId, ExpectedRoundNumber, Selected->Action->Skill,
		MimicRecord, ValidTargets, RemainingPartCount))
	{
		WaitRequest.Type = EBattleActionType::EndActivation;
		ExecuteBasicAction(WaitRequest, OutDecision.BasicActionResult);
		return false;
	}
	OutDecision.TargetUnitRoll = RandomStream.RandRange(0, ValidTargets.Num() - 1);
	const FAITargetCandidate& Target = ValidTargets[OutDecision.TargetUnitRoll];
	OutDecision.TargetPartRoll = RandomStream.RandRange(0, Target.PartIds.Num() - 1);
	OutDecision.TargetUnitInstanceId = Target.Unit->UnitInstanceId;
	OutDecision.TargetPartId = Target.PartIds[OutDecision.TargetPartRoll];

	FSkillExecutionRequest SkillRequest;
	SkillRequest.Skill = Selected->Action->Skill;
	SkillRequest.UnitInstanceId = UnitInstanceId;
	SkillRequest.ExpectedRoundNumber = ExpectedRoundNumber;
	SkillRequest.TargetUnitInstanceId = OutDecision.TargetUnitInstanceId;
	SkillRequest.TargetPartId = OutDecision.TargetPartId;
	const bool bExecuted = MimicRecord
		? ExecuteMimickedSkill(SkillRequest, *MimicRecord, OutDecision.SkillResult)
		: ExecuteSkill(SkillRequest, OutDecision.SkillResult);
	if (!bExecuted && CanUnitAct(UnitInstanceId))
	{
		WaitRequest.Type = EBattleActionType::EndActivation;
		ExecuteBasicAction(WaitRequest, OutDecision.BasicActionResult);
	}
	return bExecuted;
}

void UBattleRuntime::RecordPlayerAttack(USkillDefinition* Skill, const FSkillExecutionContext& Context)
{
	check(Skill);
	FRecordedPlayerAttack* Record = RecordedPlayerAttacks.FindByPredicate([Skill](const FRecordedPlayerAttack& Candidate)
	{
		return Candidate.Definition == Skill;
	});
	if (!Record)
	{
		Record = &RecordedPlayerAttacks.AddDefaulted_GetRef();
		Record->Definition = Skill;
	}
	Record->AttackType = Context.AttackType;
	Record->TargetMode = Context.TargetMode;
	Record->BaseDamage = Context.BaseDamage;
	Record->FractureChance = Context.FractureChance;
	Record->BleedingChance = Context.BleedingChance;
	Record->HitCount = Context.BodyStateResult.HitCount;
}
bool UBattleRuntime::CommitPreparedAction(const FGuid& ActionId, FActionCommitResult& OutResult)
{
	OutResult = FActionCommitResult();
	if (!CanAcceptAction())
	{
		OutResult.Failure = EBattleActionFailure::BattleUnavailable;
		return false;
	}
	if (!ActionId.IsValid() || ActionId != PendingActionId)
	{
		OutResult.Failure = EBattleActionFailure::InvalidActionId;
		return false;
	}
	FBattleUnitRuntime* Unit = FindMutableUnitRuntime(PendingAction.UnitInstanceId);
	if (!Unit || !Unit->Definition)
	{
		OutResult.Failure = EBattleActionFailure::UnitUnavailable;
		return false;
	}

	// 생존·차례를 다시 검사하지 않는다. 효과 실행 중 사망한 행동자도 비용을 정산한다.
	const FBattleActionRequest Request = PendingAction;
	const int32 PreviousActionPoints = Unit->CurrentActionPoints;
	int32 Delta = -Request.ActionPointCost;
	if (Request.Type == EBattleActionType::BasicAttack)
	{
		Delta = 2;
		RoundState.bBasicAttackUsed = true;
	}
	else if (Request.Type == EBattleActionType::Guard)
	{
		Delta = -1;
		Unit->bIsGuarding = true;
	}
	if (Unit->Definition->bUsesActionPoints)
	{
		ApplyActionPointDelta(*Unit, Delta);
	}
	const bool bEndsActivation = !Unit->Definition->bUsesActionPoints || Request.bEndsActivation
		|| Request.Type == EBattleActionType::Guard || Request.Type == EBattleActionType::Wait
		|| Request.Type == EBattleActionType::EndActivation;
	OutResult.ActionPointDelta = Unit->CurrentActionPoints - PreviousActionPoints;
	OutResult.CurrentActionPoints = Unit->CurrentActionPoints;
	PendingActionId.Invalidate();
	PendingAction = FBattleActionRequest();

	EvaluateBattleResult();
	if (bEndsActivation && CanUnitAct(Request.UnitInstanceId))
	{
		CompleteCurrentActivation(Request.UnitInstanceId, Request.ExpectedRoundNumber);
	}
	OutResult.bActivationEnded = !CanUnitAct(Request.UnitInstanceId);
	OutResult.bBattleEnded = Phase == EBattlePhase::Finished;
	return true;
}

bool UBattleRuntime::IsUnitDead(const FGuid& UnitInstanceId) const
{
	const FBattleUnitRuntime* Unit = FindUnitRuntime(UnitInstanceId);
	return Unit && Unit->IsDead();
}

bool UBattleRuntime::BuildStageUnitState(const FGuid& UnitInstanceId, FStageUnitState& OutStageState) const
{
	if (PendingActionId.IsValid())
	{
		return false;
	}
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

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleSessionFlowTest, "ProjectTAL.P02.BattleSessionFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleSessionFlowTest::RunTest(const FString& Parameters)
{
	const auto MakeUnit = [](const FName PartId, const int32 PartHP, const int32 TotalHP, const bool bUsesActionPoints)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = TotalHP;
		Unit->Speed = bUsesActionPoints ? 100.0f : 0.0f;
		Unit->bUsesActionPoints = bUsesActionPoints;
		Unit->MaxActionPoints = bUsesActionPoints ? 10 : 0;
		Unit->InitialActionPoints = bUsesActionPoints ? 2 : 0;
		FPartDefinition Part;
		Part.PartId = PartId;
		Part.DisplayName = FText::FromName(PartId);
		Part.MaxHP = PartHP;
		Unit->Parts.Add(Part);
		Unit->InitialTargetPartId = PartId;
		return Unit;
	};
	const FName BodyId(TEXT("Body"));
	const FName HeadId(TEXT("Head"));
	UUnitDefinition* AllyDefinition = MakeUnit(BodyId, 50, 100, true);
	UUnitDefinition* EnemyDefinition = MakeUnit(HeadId, 30, 60, false);

	// 아군 2명과 적 1마리로 새 전투를 시작한다. 실패하면 nullptr.
	const auto StartTwoAlliesOneEnemy = [&](const TCHAR* Label) -> UBattleRuntime*
	{
		UBattleRuntime* Battle = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Battle);
		const FGuid AllyAId = FGuid::NewGuid();
		const FGuid AllyBId = FGuid::NewGuid();
		if (!Party->RegisterCharacter(AllyAId, AllyDefinition) || !Party->RegisterCharacter(AllyBId, AllyDefinition))
		{
			AddError(FString::Printf(TEXT("P02 %s: 아군 파티 등록 실패"), Label));
			return nullptr;
		}
		const auto MakeAllyInput = [&](const FGuid CharacterId)
		{
			FBattleParticipantInput Input;
			Input.Definition = AllyDefinition;
			Input.PartyEquipmentState = Party;
			Input.CharacterId = CharacterId;
			return Input;
		};
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = EnemyDefinition;
		if (!Battle->StartBattle({MakeAllyInput(AllyAId), MakeAllyInput(AllyBId)}, {EnemyInput}, 1))
		{
			AddError(FString::Printf(TEXT("P02 %s: 전투 시작 실패"), Label));
			return nullptr;
		}
		return Battle;
	};

	// 모든 유닛의 전체 HP·AP·부위 HP를 한 배열로 모은다.
	const auto CaptureValues = [](const UBattleRuntime* Battle)
	{
		TArray<int32> Values;
		for (const TArray<FBattleUnitRuntime>* Units : {&Battle->GetAllies(), &Battle->GetEnemies()})
		{
			for (const FBattleUnitRuntime& Unit : *Units)
			{
				Values.Add(Unit.CurrentTotalHP);
				Values.Add(Unit.CurrentActionPoints);
				for (const FPartRuntime& Part : Unit.Parts)
				{
					Values.Add(Part.CurrentHP);
				}
			}
		}
		return Values;
	};

	// (1)(2) 아군 1명 사망은 계속, 아군 전멸은 Defeat
	{
		UBattleRuntime* Battle = StartTwoAlliesOneEnemy(TEXT("패배 전투"));
		if (!Battle)
		{
			return false;
		}
		TArray<FGuid> AllyIds;
		TArray<FGuid> EnemyIds;
		Battle->GetUnitInstanceIds(EBattleSide::Ally, AllyIds);
		Battle->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
		if (!TestEqual(TEXT("P02 아군 Runtime은 2개다"), AllyIds.Num(), 2)
			|| !TestEqual(TEXT("P02 적 Runtime은 1개다"), EnemyIds.Num(), 1))
		{
			return false;
		}
		TestEqual(TEXT("P02 시작 직후 Phase는 InProgress다"), Battle->GetBattlePhase(), EBattlePhase::InProgress);

		TestTrue(TEXT("P02 첫 아군 전체 HP를 0으로 만든다"), Battle->ChangeTotalHP(AllyIds[0], -1000));
		TestTrue(TEXT("P02 첫 아군은 사망이다"), Battle->IsUnitDead(AllyIds[0]));
		TestEqual(TEXT("P02 아군 1명 사망 후 결과는 None이다"), Battle->EvaluateBattleResult(), EBattleResult::None);
		TestEqual(TEXT("P02 아군 1명 사망 후 Phase는 InProgress다"), Battle->GetBattlePhase(), EBattlePhase::InProgress);

		TestTrue(TEXT("P02 남은 아군 전체 HP를 0으로 만든다"), Battle->ChangeTotalHP(AllyIds[1], -1000));
		TestEqual(TEXT("P02 아군 전멸 후 결과는 Defeat다"), Battle->EvaluateBattleResult(), EBattleResult::Defeat);
		TestEqual(TEXT("P02 아군 전멸 후 Phase는 Finished다"), Battle->GetBattlePhase(), EBattlePhase::Finished);

		FBattleEndResult FirstEnd;
		FBattleEndResult SecondEnd;
		TestTrue(TEXT("P02 FinishBattle 첫 호출이 성공한다"), Battle->FinishBattle(FirstEnd));
		TestTrue(TEXT("P02 FinishBattle 두 번째 호출이 성공한다"), Battle->FinishBattle(SecondEnd));
		TestEqual(TEXT("P02 첫 종료 결과는 Defeat다"), FirstEnd.Result, EBattleResult::Defeat);
		TestEqual(TEXT("P02 두 번째 종료 결과도 같다"), SecondEnd.Result, FirstEnd.Result);
		TestEqual(TEXT("P02 아군 Stage 상태 수가 같다"), SecondEnd.AllyStates.Num(), FirstEnd.AllyStates.Num());
		TestEqual(TEXT("P02 적 Stage 상태 수가 같다"), SecondEnd.EnemyStates.Num(), FirstEnd.EnemyStates.Num());
		TestEqual(TEXT("P02 아군 Stage 상태는 2개다"), FirstEnd.AllyStates.Num(), 2);
		TestEqual(TEXT("P02 적 Stage 상태는 1개다"), FirstEnd.EnemyStates.Num(), 1);
		TestEqual(TEXT("P02 확정 후 재평가해도 Defeat다"), Battle->EvaluateBattleResult(), EBattleResult::Defeat);
		TestEqual(TEXT("P02 확정 후 결과 조회도 Defeat다"), Battle->GetBattleResult(), EBattleResult::Defeat);

		// (3) 종료 후 모든 변경·행동 요청 차단
		const TArray<int32> BeforeValues = CaptureValues(Battle);
		TestFalse(TEXT("P02 종료 후 전체 HP 변경은 실패한다"), Battle->ChangeTotalHP(EnemyIds[0], -10));
		TestFalse(TEXT("P02 종료 후 부위 HP 변경은 실패한다"), Battle->ChangePartHP(EnemyIds[0], HeadId, -10));
		TestFalse(TEXT("P02 종료 후 AP 변경은 실패한다"), Battle->ChangeActionPoints(AllyIds[0], 1));
		TestFalse(TEXT("P02 종료 후 부위 상태 변경은 실패한다"),
			Battle->SetPartState(EnemyIds[0], HeadId, EPartState::Damaged));
		FGuid ActivatedId;
		int32 ActivatedRound = 0;
		TestFalse(TEXT("P02 종료 후 차례 시작은 실패한다"), Battle->BeginCurrentActivation(ActivatedId, ActivatedRound));

		FBattleActionRequest WaitRequest;
		WaitRequest.UnitInstanceId = AllyIds[0];
		WaitRequest.ExpectedRoundNumber = 1;
		WaitRequest.Type = EBattleActionType::Wait;
		FActionCommitResult WaitResult;
		TestFalse(TEXT("P02 종료 후 대기 행동은 실패한다"), Battle->ExecuteBasicAction(WaitRequest, WaitResult));
		TestEqual(TEXT("P02 대기 실패 이유는 BattleUnavailable이다"), WaitResult.Failure,
			EBattleActionFailure::BattleUnavailable);
		TestEqual(TEXT("P02 종료 후 행동 가능 검사는 BattleUnavailable이다"), Battle->CanExecuteAction(WaitRequest),
			EBattleActionFailure::BattleUnavailable);
		FAIActionDecision Decision;
		TestFalse(TEXT("P02 종료 후 적 행동은 실패한다"), Battle->RunEnemyActivation(EnemyIds[0], 1, Decision));
		TestTrue(TEXT("P02 종료 후 차단 호출 전후 HP·부위 HP·AP가 같다"), CaptureValues(Battle) == BeforeValues);
		TestEqual(TEXT("P02 차단 호출 후에도 Phase는 Finished다"), Battle->GetBattlePhase(), EBattlePhase::Finished);
	}

	// (4) 적 전멸은 Victory
	{
		UBattleRuntime* Battle = StartTwoAlliesOneEnemy(TEXT("승리 전투"));
		if (!Battle)
		{
			return false;
		}
		TArray<FGuid> EnemyIds;
		Battle->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
		TestTrue(TEXT("P02 적 전체 HP를 0으로 만든다"), EnemyIds.Num() == 1 && Battle->ChangeTotalHP(EnemyIds[0], -1000));
		TestEqual(TEXT("P02 적 전멸 후 결과는 Victory다"), Battle->EvaluateBattleResult(), EBattleResult::Victory);
		TestEqual(TEXT("P02 적 전멸 후 Phase는 Finished다"), Battle->GetBattlePhase(), EBattlePhase::Finished);
	}

	// (5) 실제 플레이에서는 생기지 않는 동시 전멸을 Invalid로 막는 방어 코드 검증
	{
		UBattleRuntime* Battle = StartTwoAlliesOneEnemy(TEXT("동시 전멸 전투"));
		if (!Battle)
		{
			return false;
		}
		TArray<FGuid> AllIds;
		TArray<FGuid> EnemyIds;
		Battle->GetUnitInstanceIds(EBattleSide::Ally, AllIds);
		Battle->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
		AllIds.Append(EnemyIds);
		for (const FGuid& UnitId : AllIds)
		{
			TestTrue(TEXT("P02 직접 API로 유닛 전체 HP를 0으로 만든다"), Battle->ChangeTotalHP(UnitId, -1000));
		}
		TestEqual(TEXT("P02 양 진영 전멸 후 결과는 Invalid다"), Battle->EvaluateBattleResult(), EBattleResult::Invalid);
		TestEqual(TEXT("P02 양 진영 전멸 후 Phase는 Finished다"), Battle->GetBattlePhase(), EBattlePhase::Finished);
	}

	// (6) 유닛별 사망 조건
	{
		const FName CoreId(TEXT("Core"));
		const FName LeftId(TEXT("Left"));
		const FName RightId(TEXT("Right"));
		const auto MakeConditionUnit = [](const TOptional<EDeathConditionType> ConditionType,
			const TArray<FName>& ConditionPartIds, const TArray<FName>& PartIds)
		{
			UUnitDefinition* Definition = NewObject<UUnitDefinition>();
			Definition->MaxTotalHP = 100;
			if (ConditionType.IsSet())
			{
				FDeathConditionDefinition& Condition = Definition->DeathConditions.AddDefaulted_GetRef();
				Condition.Type = ConditionType.GetValue();
				Condition.PartIds = ConditionPartIds;
			}
			FBattleUnitRuntime Unit;
			Unit.Definition = Definition;
			Unit.CurrentTotalHP = 100;
			for (const FName PartId : PartIds)
			{
				FPartRuntime& Part = Unit.Parts.AddDefaulted_GetRef();
				Part.PartId = PartId;
				Part.CurrentHP = 10;
			}
			return Unit;
		};
		const auto FindPart = [](FBattleUnitRuntime& Unit, const FName PartId)
		{
			return Unit.Parts.FindByPredicate([PartId](const FPartRuntime& Part) { return Part.PartId == PartId; });
		};

		FBattleUnitRuntime NoCondition = MakeConditionUnit({}, {}, {CoreId});
		FindPart(NoCondition, CoreId)->CurrentHP = 0;
		TestFalse(TEXT("P02 조건 없음: 부위 HP 0이어도 전체 HP가 남으면 생존"), NoCondition.IsDead());
		NoCondition.CurrentTotalHP = 0;
		TestTrue(TEXT("P02 조건 없음: 전체 HP 0이면 사망"), NoCondition.IsDead());

		FBattleUnitRuntime AnyPart = MakeConditionUnit(EDeathConditionType::AnyPartDepleted, {LeftId, RightId},
			{LeftId, RightId});
		TestFalse(TEXT("P02 AnyPartDepleted: 지정 부위 HP가 모두 남으면 생존"), AnyPart.IsDead());
		FindPart(AnyPart, RightId)->CurrentHP = 0;
		TestTrue(TEXT("P02 AnyPartDepleted: 지정 부위 하나가 0이면 사망"), AnyPart.IsDead());

		FBattleUnitRuntime AllParts = MakeConditionUnit(EDeathConditionType::AllPartsDepleted, {LeftId, RightId},
			{LeftId, RightId});
		FindPart(AllParts, LeftId)->CurrentHP = 0;
		TestFalse(TEXT("P02 AllPartsDepleted: 지정 부위 하나만 0이면 생존"), AllParts.IsDead());
		FindPart(AllParts, RightId)->CurrentHP = 0;
		TestTrue(TEXT("P02 AllPartsDepleted: 지정 부위 둘 다 0이면 사망"), AllParts.IsDead());

		FBattleUnitRuntime DamagedCore = MakeConditionUnit(EDeathConditionType::AnyPartDepleted, {CoreId}, {CoreId});
		FindPart(DamagedCore, CoreId)->State = EPartState::Damaged;
		FindPart(DamagedCore, CoreId)->CurrentHP = 5;
		TestFalse(TEXT("P02 핵심 부위가 손상 상태여도 HP가 남으면 생존"), DamagedCore.IsDead());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoundTurnOrderTest, "ProjectTAL.P05.RoundTurnOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRoundTurnOrderTest::RunTest(const FString& Parameters)
{
	const auto MakeUnit = [](const float Speed, const bool bAlly)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = 100;
		Unit->Speed = Speed;
		Unit->bUsesActionPoints = bAlly;
		Unit->MaxActionPoints = bAlly ? 10 : 0;
		Unit->InitialActionPoints = bAlly ? 2 : 0;
		FPartDefinition Part;
		Part.PartId = TEXT("Body");
		Part.DisplayName = FText::FromName(Part.PartId);
		Part.MaxHP = 50;
		Unit->Parts.Add(Part);
		Unit->InitialTargetPartId = Part.PartId;
		return Unit;
	};
	UUnitDefinition* Ally11 = MakeUnit(11.0f, true);
	UUnitDefinition* Ally10 = MakeUnit(10.0f, true);
	UUnitDefinition* Ally10B = MakeUnit(10.0f, true);
	UUnitDefinition* Enemy11 = MakeUnit(11.0f, false);
	UUnitDefinition* Enemy10 = MakeUnit(10.0f, false);
	UUnitDefinition* Enemy10B = MakeUnit(10.0f, false);

	// 아군 2명(슬롯 0·1)과 적 2마리(슬롯 0·1)로 새 전투를 시작한다. 실패하면 nullptr.
	const auto StartBattle = [&](const int32 Seed, UUnitDefinition* AllyA, UUnitDefinition* AllyB,
		UUnitDefinition* EnemyA, UUnitDefinition* EnemyB) -> UBattleRuntime*
	{
		UBattleRuntime* Battle = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Battle);
		const FGuid AllyAId = FGuid::NewGuid();
		const FGuid AllyBId = FGuid::NewGuid();
		if (!Party->RegisterCharacter(AllyAId, AllyA) || !Party->RegisterCharacter(AllyBId, AllyB))
		{
			AddError(FString::Printf(TEXT("P05 Seed %d: 아군 파티 등록 실패"), Seed));
			return nullptr;
		}
		const auto MakeInput = [&](UUnitDefinition* Definition, const FGuid CharacterId)
		{
			FBattleParticipantInput Input;
			Input.Definition = Definition;
			if (CharacterId.IsValid())
			{
				Input.PartyEquipmentState = Party;
				Input.CharacterId = CharacterId;
			}
			return Input;
		};
		if (!Battle->StartBattle({MakeInput(AllyA, AllyAId), MakeInput(AllyB, AllyBId)},
			{MakeInput(EnemyA, FGuid()), MakeInput(EnemyB, FGuid())}, Seed))
		{
			AddError(FString::Printf(TEXT("P05 Seed %d: 전투 시작 실패"), Seed));
			return nullptr;
		}
		return Battle;
	};
	const auto StartDefault = [&](const int32 Seed) { return StartBattle(Seed, Ally11, Ally10, Enemy11, Enemy10); };

	// 현재 차례를 대기로 넘긴다.
	const auto Wait = [](UBattleRuntime* Battle, const FGuid& UnitId, const int32 RoundNumber)
	{
		FBattleActionRequest Request;
		Request.UnitInstanceId = UnitId;
		Request.ExpectedRoundNumber = RoundNumber;
		Request.Type = EBattleActionType::Wait;
		FActionCommitResult Result;
		return Battle->ExecuteBasicAction(Request, Result);
	};

	// 순서 목록을 (진영, 슬롯 번호, Roll) 값 배열로 바꾼다. 적 GUID는 전투마다 달라 SlotId로 비교한다.
	const auto OrderKey = [](const FBattleRoundState& View)
	{
		TArray<int32> Key;
		for (const FRoundOrderEntry& Entry : View.OrderedEntries)
		{
			Key.Add(static_cast<int32>(Entry.SlotId.Side));
			Key.Add(Entry.SlotId.Index);
			Key.Add(Entry.RandomRoll);
		}
		return Key;
	};

	// 슬롯 고정 순서(아군 0·1, 적 0·1)로 Roll을 모은다.
	const auto RollsBySlot = [](const FBattleRoundState& View)
	{
		TArray<int32> Rolls;
		Rolls.Init(0, 4);
		for (const FRoundOrderEntry& Entry : View.OrderedEntries)
		{
			const int32 Slot = (Entry.SlotId.Side == EBattleSide::Ally ? 0 : 2) + Entry.SlotId.Index;
			if (Rolls.IsValidIndex(Slot))
			{
				Rolls[Slot] = Entry.RandomRoll;
			}
		}
		return Rolls;
	};

	// (1)(2) 고정 Seed 3라운드 진행. 순서 키 배열과 라운드별 Roll을 돌려준다.
	const auto RunThreeRounds = [&](const int32 Seed, TArray<TArray<int32>>& OutKeys, TArray<TArray<int32>>& OutRolls)
	{
		UBattleRuntime* Battle = StartDefault(Seed);
		if (!Battle)
		{
			return false;
		}
		TArray<FGuid> AliveIds;
		TArray<FGuid> EnemyIds;
		Battle->GetUnitInstanceIds(EBattleSide::Ally, AliveIds);
		Battle->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
		AliveIds.Append(EnemyIds);
		if (!TestEqual(TEXT("P05 생존 유닛은 4명이다"), AliveIds.Num(), 4))
		{
			return false;
		}

		for (int32 Round = 1; Round <= 3; ++Round)
		{
			TArray<FGuid> Activated;
			for (int32 Turn = 0; Turn < 4; ++Turn)
			{
				FGuid UnitId;
				int32 RoundNumber = 0;
				if (!TestTrue(FString::Printf(TEXT("P05 %d라운드 %d번째 차례 시작"), Round, Turn + 1),
					Battle->BeginCurrentActivation(UnitId, RoundNumber)))
				{
					return false;
				}
				TestEqual(FString::Printf(TEXT("P05 %d라운드 %d번째 차례의 라운드 번호"), Round, Turn + 1),
					RoundNumber, Round);
				Activated.Add(UnitId);

				if (Turn == 0)
				{
					FBattleRoundState View;
					FBattleRoundState ViewAgain;
					FGuid CurrentId;
					if (!TestTrue(TEXT("P05 라운드 조회 성공"), Battle->GetCurrentRoundView(View, CurrentId))
						|| !TestEqual(TEXT("P05 라운드 Entry는 4개다"), View.OrderedEntries.Num(), 4))
					{
						return false;
					}
					TestEqual(TEXT("P05 조회한 라운드 번호"), View.RoundNumber, Round);
					Battle->GetCurrentRoundView(ViewAgain, CurrentId);
					TestTrue(TEXT("P05 같은 라운드에서 두 번 조회해도 순서·Roll이 같다"),
						OrderKey(View) == OrderKey(ViewAgain));
					for (const FRoundOrderEntry& Entry : View.OrderedEntries)
					{
						TestTrue(TEXT("P05 Roll은 1~8이다"), Entry.RandomRoll >= 1 && Entry.RandomRoll <= 8);
						TestEqual(TEXT("P05 최종 속도 = 기본 속도 + Roll"), Entry.FinalSpeed,
							Entry.BaseSpeed + Entry.RandomRoll);
					}
					OutKeys.Add(OrderKey(View));
					OutRolls.Add(RollsBySlot(View));
				}

				if (!TestTrue(TEXT("P05 대기로 차례를 넘긴다"), Wait(Battle, UnitId, RoundNumber)))
				{
					return false;
				}
			}

			// 생존 4명이 정확히 한 번씩 차례를 받았다.
			for (const FGuid& AliveId : AliveIds)
			{
				TestEqual(FString::Printf(TEXT("P05 %d라운드에 유닛 차례는 정확히 한 번이다"), Round),
					Activated.FilterByPredicate([&AliveId](const FGuid& Id) { return Id == AliveId; }).Num(), 1);
			}
		}

		FGuid NextId;
		int32 NextRound = 0;
		TestTrue(TEXT("P05 4번째 라운드 차례 시작"), Battle->BeginCurrentActivation(NextId, NextRound));
		TestEqual(TEXT("P05 3라운드의 4번째 차례 뒤 라운드 번호는 4다"), NextRound, 4);
		return true;
	};

	{
		TArray<TArray<int32>> FirstKeys;
		TArray<TArray<int32>> FirstRolls;
		TArray<TArray<int32>> SecondKeys;
		TArray<TArray<int32>> SecondRolls;
		if (RunThreeRounds(7, FirstKeys, FirstRolls) && RunThreeRounds(7, SecondKeys, SecondRolls)
			&& TestEqual(TEXT("P05 첫 실행 3라운드 기록"), FirstRolls.Num(), 3)
			&& TestEqual(TEXT("P05 둘째 실행 3라운드 기록"), SecondKeys.Num(), 3))
		{
			TestFalse(TEXT("P05 Roll이 라운드마다 다시 뽑힌다 (3라운드가 모두 같지 않음)"),
				FirstRolls[0] == FirstRolls[1] && FirstRolls[1] == FirstRolls[2]);
			TestTrue(TEXT("P05 같은 Seed 재실행은 순서·Roll이 같다"), FirstKeys == SecondKeys);
		}
	}

	// (3) 사망 유닛 제거. 사례마다 새 전투를 쓴다.
	const auto ContainsUnit = [](const FBattleRoundState& View, const FGuid& UnitId)
	{
		return View.OrderedEntries.ContainsByPredicate(
			[&UnitId](const FRoundOrderEntry& Entry) { return Entry.UnitInstanceId == UnitId; });
	};

	// a. 아직 차례가 오지 않은 유닛 사망
	{
		UBattleRuntime* Battle = StartDefault(11);
		FGuid FirstId;
		int32 Round = 0;
		FBattleRoundState Before;
		FGuid CurrentId;
		if (Battle && TestTrue(TEXT("P05 3a 첫 차례 시작"), Battle->BeginCurrentActivation(FirstId, Round))
			&& TestTrue(TEXT("P05 3a 사망 전 조회"), Battle->GetCurrentRoundView(Before, CurrentId))
			&& TestEqual(TEXT("P05 3a 사망 전 Entry는 4개다"), Before.OrderedEntries.Num(), 4))
		{
			const FGuid DeadId = Before.OrderedEntries[2].UnitInstanceId;
			TestTrue(TEXT("P05 3a 미행동 유닛 사망"), Battle->ChangeTotalHP(DeadId, -1000));
			FBattleRoundState After;
			Battle->GetCurrentRoundView(After, CurrentId);
			TestEqual(TEXT("P05 3a 사망 후 Entry는 3개다"), After.OrderedEntries.Num(), 3);
			TestFalse(TEXT("P05 3a 사망 유닛이 현재 목록에서 빠진다"), ContainsUnit(After, DeadId));
			TestEqual(TEXT("P05 3a 현재 위치 유지"), After.CurrentEntryIndex, 0);
			TestEqual(TEXT("P05 3a 현재 유닛 유지"), CurrentId, FirstId);

			TArray<FGuid> Activated;
			FGuid UnitId = FirstId;
			int32 UnitRound = Round;
			bool bOk = true;
			for (int32 Turn = 0; Turn < 3 && bOk; ++Turn)
			{
				if (Turn > 0)
				{
					bOk = TestTrue(TEXT("P05 3a 남은 차례 시작"), Battle->BeginCurrentActivation(UnitId, UnitRound));
				}
				if (bOk)
				{
					TestEqual(TEXT("P05 3a 남은 차례는 1라운드다"), UnitRound, 1);
					Activated.Add(UnitId);
					bOk = TestTrue(TEXT("P05 3a 대기"), Wait(Battle, UnitId, UnitRound));
				}
			}
			TestFalse(TEXT("P05 3a 사망 유닛은 그 라운드에 차례가 없다"), Activated.Contains(DeadId));

			FGuid NextId;
			int32 NextRound = 0;
			FBattleRoundState NextView;
			if (bOk && TestTrue(TEXT("P05 3a 다음 라운드 차례 시작"), Battle->BeginCurrentActivation(NextId, NextRound))
				&& TestTrue(TEXT("P05 3a 다음 라운드 조회"), Battle->GetCurrentRoundView(NextView, CurrentId)))
			{
				TestEqual(TEXT("P05 3a 다음 라운드 번호는 2다"), NextView.RoundNumber, 2);
				TestEqual(TEXT("P05 3a 다음 라운드 Entry는 3개다"), NextView.OrderedEntries.Num(), 3);
				TestFalse(TEXT("P05 3a 사망 유닛은 다음 라운드 목록에도 없다"), ContainsUnit(NextView, DeadId));
			}
		}
	}

	// b. 이미 행동한 유닛 사망 (2번째 차례 중 1번째 유닛)
	{
		UBattleRuntime* Battle = StartDefault(12);
		FGuid FirstId;
		FGuid SecondId;
		int32 Round = 0;
		FBattleRoundState Before;
		FGuid CurrentId;
		if (Battle && TestTrue(TEXT("P05 3b 첫 차례 시작"), Battle->BeginCurrentActivation(FirstId, Round))
			&& TestTrue(TEXT("P05 3b 첫 차례 대기"), Wait(Battle, FirstId, Round))
			&& TestTrue(TEXT("P05 3b 둘째 차례 시작"), Battle->BeginCurrentActivation(SecondId, Round))
			&& TestTrue(TEXT("P05 3b 사망 전 조회"), Battle->GetCurrentRoundView(Before, CurrentId)))
		{
			TestEqual(TEXT("P05 3b 사망 전 현재 위치는 1이다"), Before.CurrentEntryIndex, 1);
			TestTrue(TEXT("P05 3b 행동한 유닛 사망"), Battle->ChangeTotalHP(FirstId, -1000));
			FBattleRoundState After;
			Battle->GetCurrentRoundView(After, CurrentId);
			TestEqual(TEXT("P05 3b 사망 후 Entry는 3개다"), After.OrderedEntries.Num(), 3);
			TestFalse(TEXT("P05 3b 사망 유닛이 목록에서 빠진다"), ContainsUnit(After, FirstId));
			TestEqual(TEXT("P05 3b 현재 위치가 1 줄어든다"), After.CurrentEntryIndex, Before.CurrentEntryIndex - 1);
			TestEqual(TEXT("P05 3b 현재 유닛 유지"), CurrentId, SecondId);
			TestTrue(TEXT("P05 3b 진행 중 표시 유지"), After.bActivationInProgress);
		}
	}

	// c. 차례 진행 중인 유닛 사망
	{
		UBattleRuntime* Battle = StartDefault(13);
		FGuid FirstId;
		int32 Round = 0;
		FBattleRoundState Before;
		FGuid CurrentId;
		if (Battle && TestTrue(TEXT("P05 3c 첫 차례 시작"), Battle->BeginCurrentActivation(FirstId, Round))
			&& TestTrue(TEXT("P05 3c 사망 전 조회"), Battle->GetCurrentRoundView(Before, CurrentId))
			&& TestEqual(TEXT("P05 3c 사망 전 Entry는 4개다"), Before.OrderedEntries.Num(), 4))
		{
			const FGuid ExpectedNextId = Before.OrderedEntries[1].UnitInstanceId;
			TestTrue(TEXT("P05 3c 진행 중 유닛 사망"), Battle->ChangeTotalHP(FirstId, -1000));
			FBattleRoundState After;
			if (TestTrue(TEXT("P05 3c 사망 후 조회"), Battle->GetCurrentRoundView(After, CurrentId)))
			{
				TestEqual(TEXT("P05 3c 사망 후 Entry는 3개다"), After.OrderedEntries.Num(), 3);
				TestFalse(TEXT("P05 3c 진행 중 표시가 꺼진다"), After.bActivationInProgress);
				TestFalse(TEXT("P05 3c 사망 유닛이 목록에서 빠진다"), ContainsUnit(After, FirstId));
			}
			FGuid NextId;
			int32 NextRound = 0;
			TestTrue(TEXT("P05 3c 다음 차례 시작"), Battle->BeginCurrentActivation(NextId, NextRound));
			TestEqual(TEXT("P05 3c 다음 차례는 사망 전 목록의 바로 다음 유닛이다"), NextId, ExpectedNextId);
			TestEqual(TEXT("P05 3c 다음 차례는 같은 라운드다"), NextRound, 1);
		}
	}

	// (4) 동률 규칙: FinalSpeed DESC → BaseSpeed DESC → Ally 먼저 → Slot Index ASC
	{
		int32 BaseSpeedTies = 0;
		int32 SideTies = 0;
		int32 SlotTies = 0;
		int32 EnemySlotTies = 0;
		bool bOrderValid = true;
		// 기본 구성, 아군 10·10(아군끼리 동률), 적 10·10(적끼리 동률) 구성을 각각 Seed 1~200으로 돌린다.
		const TArray<TArray<UUnitDefinition*>> Configs = {
			{Ally11, Ally10, Enemy11, Enemy10},
			{Ally10, Ally10B, Enemy11, Enemy10},
			{Ally11, Ally10, Enemy10, Enemy10B}};
		for (const TArray<UUnitDefinition*>& Config : Configs)
		{
			for (int32 Seed = 1; Seed <= 200 && bOrderValid; ++Seed)
			{
				UBattleRuntime* Battle = StartBattle(Seed, Config[0], Config[1], Config[2], Config[3]);
				FBattleRoundState View;
				FGuid CurrentId;
				if (!Battle || !TestTrue(TEXT("P05 동률 검사 라운드 조회"), Battle->GetCurrentRoundView(View, CurrentId))
					|| !TestEqual(TEXT("P05 동률 검사 Entry는 4개다"), View.OrderedEntries.Num(), 4))
				{
					bOrderValid = false;
					break;
				}
				for (int32 Index = 0; Index + 1 < View.OrderedEntries.Num(); ++Index)
				{
					const FRoundOrderEntry& A = View.OrderedEntries[Index];
					const FRoundOrderEntry& B = View.OrderedEntries[Index + 1];
					bool bPairValid = false;
					if (A.FinalSpeed != B.FinalSpeed)
					{
						bPairValid = A.FinalSpeed > B.FinalSpeed;
					}
					else if (A.BaseSpeed != B.BaseSpeed)
					{
						bPairValid = A.BaseSpeed > B.BaseSpeed;
						++BaseSpeedTies;
					}
					else if (A.SlotId.Side != B.SlotId.Side)
					{
						bPairValid = A.SlotId.Side == EBattleSide::Ally;
						++SideTies;
					}
					else
					{
						bPairValid = A.SlotId.Index < B.SlotId.Index;
						++SlotTies;
						EnemySlotTies += A.SlotId.Side == EBattleSide::Enemy ? 1 : 0;
					}
					if (!bPairValid)
					{
						AddError(FString::Printf(TEXT("P05 Seed %d: %d번째와 %d번째 Entry가 동률 규칙을 어긴다"),
							Seed, Index, Index + 1));
						bOrderValid = false;
					}
				}
			}
		}
		TestTrue(TEXT("P05 Seed 1~200 모든 인접 쌍이 동률 규칙을 지킨다"), bOrderValid);
		TestTrue(TEXT("P05 최종 속도 같고 기본 속도로 갈린 경우가 생겼다"), BaseSpeedTies > 0);
		TestTrue(TEXT("P05 최종·기본 속도 같고 아군·적으로 갈린 경우가 생겼다"), SideTies > 0);
		TestTrue(TEXT("P05 최종·기본 속도 같고 같은 진영 슬롯 번호로 갈린 경우가 생겼다"), SlotTies > 0);
		TestTrue(TEXT("P05 적끼리 최종·기본 속도 같아 슬롯 번호로 갈린 경우가 생겼다"), EnemySlotTies > 0);
	}

	// (5) UI 조회 경계
	{
		UBattleRuntime* Fresh = NewObject<UBattleRuntime>();
		FBattleRoundState View;
		FGuid CurrentId;
		TestFalse(TEXT("P05 전투 시작 전 라운드 조회는 실패한다"), Fresh->GetCurrentRoundView(View, CurrentId));

		UBattleRuntime* Battle = StartDefault(21);
		FGuid BegunId;
		int32 Round = 0;
		if (Battle && TestTrue(TEXT("P05 UI 첫 차례 시작"), Battle->BeginCurrentActivation(BegunId, Round))
			&& TestTrue(TEXT("P05 UI 라운드 조회 성공"), Battle->GetCurrentRoundView(View, CurrentId)))
		{
			TestEqual(TEXT("P05 UI 라운드 번호는 1이다"), View.RoundNumber, 1);
			TestEqual(TEXT("P05 UI Entry는 4개다"), View.OrderedEntries.Num(), 4);
			TestEqual(TEXT("P05 UI 현재 위치는 0이다"), View.CurrentEntryIndex, 0);
			TestEqual(TEXT("P05 UI 현재 유닛은 차례 시작 반환값과 같다"), CurrentId, BegunId);

			const TArray<int32> OriginalKey = OrderKey(View);
			View.OrderedEntries.Empty();
			View.CurrentEntryIndex = 3;
			FBattleRoundState Requeried;
			FGuid RequeriedId;
			Battle->GetCurrentRoundView(Requeried, RequeriedId);
			TestEqual(TEXT("P05 UI 복사본을 비워도 내부 Entry는 4개다"), Requeried.OrderedEntries.Num(), 4);
			TestTrue(TEXT("P05 UI 복사본을 고쳐도 내부 순서·Roll이 같다"), OrderKey(Requeried) == OriginalKey);
			TestEqual(TEXT("P05 UI 복사본을 고쳐도 내부 현재 위치는 0이다"), Requeried.CurrentEntryIndex, 0);
			TestEqual(TEXT("P05 UI 복사본을 고쳐도 현재 유닛이 같다"), RequeriedId, BegunId);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpeedHitChanceTest, "ProjectTAL.P50.SpeedHitChance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpeedHitChanceTest::RunTest(const FString& Parameters)
{
	const auto MakeInput = [](const double Accuracy, const double Evasion, const double Speed)
	{
		FHitCheckInput Input;
		Input.Accuracy = Accuracy;
		Input.Evasion = Evasion;
		Input.TargetSpeed = Speed;
		return Input;
	};

	// TC01~07: 순수 계산
	FHitCheckInput Input = MakeInput(82.0, 8.0, 11.0);
	TestEqual(TEXT("P50 TC01 명중82 대 회피8·속도11은 68.5"), CalculateHitChance(Input), 68.5);
	Input.ConditionalAccuracyBonus = 5.0;
	TestEqual(TEXT("P50 TC02 명중 보정 +5는 73.5"), CalculateHitChance(Input), 73.5);
	TestEqual(TEXT("P50 TC03 명중84 대 회피8·속도9는 71.5"), CalculateHitChance(MakeInput(84.0, 8.0, 9.0)), 71.5);
	TestEqual(TEXT("P50 TC04 속도10은 71.0 (속도+1=회피+0.5)"), CalculateHitChance(MakeInput(84.0, 8.0, 10.0)), 71.0);
	Input = MakeInput(82.0, 8.0, 11.0);
	Input.SkillModifier = 0.09;
	TestEqual(TEXT("P50 TC05 68.59는 68.5로 버림"), CalculateHitChance(Input), 68.5);
	TestEqual(TEXT("P50 TC06 원값 120은 95"), CalculateHitChance(MakeInput(120.0, 0.0, 0.0)), 95.0);
	TestEqual(TEXT("P50 TC06 원값 -30은 5"), CalculateHitChance(MakeInput(-30.0, 0.0, 0.0)), 5.0);
	Input = MakeInput(0.0, 1000.0, 0.0);
	Input.ConditionalAccuracyBonus = 5.0;
	Input.bAlwaysHits = true;
	TestEqual(TEXT("P50 TC07 필중+보정+회피1000은 100"), CalculateHitChance(Input), 100.0);
	bool bAllAlwaysHit = true;
	for (int32 Seed = 0; Seed < 2000; ++Seed)
	{
		FRandomStream Stream(Seed);
		const FHitCheckResult Result = ResolveDirectHit(Input, FGuid(), NAME_None, Stream);
		bAllAlwaysHit &= Result.bHit && Result.Roll >= 1 && Result.Roll <= 1000;
	}
	TestTrue(TEXT("P50 TC07 필중은 1~1000 모든 Roll 적중"), bAllAlwaysHit);

	// TC03 자산 값: 목중 82/8/9, 장산범 84/8/11
	const UUnitDefinition* Mokjung = LoadObject<UUnitDefinition>(nullptr,
		TEXT("/Game/DataAssets/UnitDefinition/Ally/UDA_Mokjung.UDA_Mokjung"));
	const UUnitDefinition* Jangsan = LoadObject<UUnitDefinition>(nullptr,
		TEXT("/Game/DataAssets/UnitDefinition/Enemy/UDA_Jangsan.UDA_Jangsan"));
	if (TestNotNull(TEXT("P50 목중 자산 로드"), Mokjung) && TestNotNull(TEXT("P50 장산범 자산 로드"), Jangsan))
	{
		TestEqual(TEXT("P50 목중 명중 82"), Mokjung->Accuracy, 82.0f);
		TestEqual(TEXT("P50 목중 회피 8"), Mokjung->EvasionRate, 8.0f);
		TestEqual(TEXT("P50 목중 속도 9"), Mokjung->Speed, 9.0f);
		TestEqual(TEXT("P50 장산범 명중 84"), Jangsan->Accuracy, 84.0f);
		TestEqual(TEXT("P50 장산범 회피 8"), Jangsan->EvasionRate, 8.0f);
		TestEqual(TEXT("P50 장산범 속도 11"), Jangsan->Speed, 11.0f);
		TestEqual(TEXT("P50 TC01 자산 목중→장산범 68.5"), CalculateHitChance(
			MakeInput(Mokjung->Accuracy, Jangsan->EvasionRate, Jangsan->Speed)), 68.5);
		TestEqual(TEXT("P50 TC03 자산 장산범→목중 71.5"), CalculateHitChance(
			MakeInput(Jangsan->Accuracy, Mokjung->EvasionRate, Mokjung->Speed)), 71.5);
	}

	// 소수 판정: 68.5%에서 Roll 685는 적중, 686은 빗나감
	const auto FindSeedForFirstRoll = [](const int32 Roll) -> int32
	{
		for (int32 Seed = 0; Seed < 1000000; ++Seed)
		{
			FRandomStream Stream(Seed);
			if (Stream.RandRange(1, 1000) == Roll)
			{
				return Seed;
			}
		}
		return INDEX_NONE;
	};
	const FHitCheckInput DecimalInput = MakeInput(82.0, 8.0, 11.0);
	for (const int32 Roll : {685, 686})
	{
		const int32 Seed = FindSeedForFirstRoll(Roll);
		if (!TestNotEqual(FString::Printf(TEXT("P50 첫 Roll %d Seed 찾기"), Roll), Seed, int32(INDEX_NONE)))
		{
			continue;
		}
		FRandomStream Stream(Seed);
		const FHitCheckResult Result = ResolveDirectHit(DecimalInput, FGuid(), NAME_None, Stream);
		TestEqual(FString::Printf(TEXT("P50 소수 판정 Roll %d"), Roll), Result.Roll, Roll);
		TestEqual(TEXT("P50 소수 판정 적중률 68.5"), Result.HitChance, 68.5f);
		TestEqual(FString::Printf(TEXT("P50 68.5%%에서 Roll %d 적중 여부"), Roll), Result.bHit, Roll == 685);
	}

	// TC08~10·회귀: 실제 ExecuteSkill. 공격자는 적(무기 조건 없음), 대상은 아군 명중82 대 회피8·속도11.
	const FName RootId(TEXT("Root"));
	const FName ChildId(TEXT("Child"));
	const FName HandIds[3] = {TEXT("HandA"), TEXT("HandB"), TEXT("HandC")};
	const auto MakeUnit = [](const TArray<FName>& PartIds, const float Speed)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = 100000;
		Unit->Speed = Speed;
		Unit->bUsesActionPoints = true;
		Unit->MaxActionPoints = 10;
		Unit->InitialActionPoints = 10;
		for (const FName PartId : PartIds)
		{
			FPartDefinition Part;
			Part.PartId = PartId;
			Part.DisplayName = FText::FromName(PartId);
			Part.MaxHP = 10000;
			Unit->Parts.Add(Part);
		}
		Unit->InitialTargetPartId = PartIds[0];
		return Unit;
	};
	UUnitDefinition* Attacker = MakeUnit({HandIds[0], HandIds[1], HandIds[2]}, 100.0f);
	Attacker->Accuracy = 82.0f;
	UUnitDefinition* Target = MakeUnit({RootId, ChildId}, 11.0f);
	Target->EvasionRate = 8.0f;
	Target->Parts[0].ConnectedPartIds = {ChildId};
	Target->Parts[1].ConnectedPartIds = {RootId};
	USkillDefinition* Skill = NewObject<USkillDefinition>();
	Skill->SkillId = TEXT("P50TestSkill");
	Skill->DisplayName = FText::FromString(TEXT("P50 Test Skill"));
	Skill->AttackType = EAttackType::Slash;
	Skill->BaseDamage = 1.0f;
	Skill->UsageParts.PartIds = {HandIds[0]};
	Skill->ActionPointCost = 1;
	Skill->bAlwaysHits = false;

	struct FP50Battle
	{
		UBattleRuntime* Runtime = nullptr;
		FGuid AttackerId;
		FGuid TargetId;
		int32 Round = 0;
	};
	const int32 Seed = 50;
	const auto StartBattle = [&](const TCHAR* Label)
	{
		FP50Battle Battle;
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Runtime);
		FBattleParticipantInput TargetInput;
		TargetInput.Definition = Target;
		TargetInput.PartyEquipmentState = Party;
		TargetInput.CharacterId = FGuid::NewGuid();
		FBattleParticipantInput AttackerInput;
		AttackerInput.Definition = Attacker;
		FGuid ActiveId;
		if (!Party->RegisterCharacter(TargetInput.CharacterId, Target)
			|| !Runtime->StartBattle({TargetInput}, {AttackerInput}, Seed)
			|| !Runtime->BeginCurrentActivation(ActiveId, Battle.Round))
		{
			AddError(FString::Printf(TEXT("P50 %s: 전투 시작 실패"), Label));
			return Battle;
		}
		if (Runtime->GetEnemies().IsEmpty() || Runtime->GetAllies().IsEmpty())
		{
			AddError(FString::Printf(TEXT("P50 %s: 참가 유닛 없음"), Label));
			return Battle;
		}
		Battle.AttackerId = Runtime->GetEnemies()[0].UnitInstanceId;
		Battle.TargetId = Runtime->GetAllies()[0].UnitInstanceId;
		if (!TestEqual(FString::Printf(TEXT("P50 %s: 공격자가 먼저 행동"), Label), ActiveId, Battle.AttackerId))
		{
			return Battle;
		}
		Battle.Runtime = Runtime;
		return Battle;
	};
	const auto MakeRequest = [&](const FP50Battle& Battle)
	{
		FSkillExecutionRequest Request;
		Request.Skill = Skill;
		Request.UnitInstanceId = Battle.AttackerId;
		Request.ExpectedRoundNumber = Battle.Round;
		Request.TargetUnitInstanceId = Battle.TargetId;
		Request.TargetPartId = RootId;
		return Request;
	};
	// 라운드 순서 Roll 2회 뒤의 난수열. 명중 Roll과 적중 뒤 상태 난수를 순서대로 따라간다.
	const auto MakeExpectedStream = [Seed]()
	{
		FRandomStream Expected(Seed);
		Expected.RandRange(1, 8);
		Expected.RandRange(1, 8);
		return Expected;
	};
	const auto CheckRollSequence = [&](const TCHAR* Label, const FSkillExecutionResult& Result,
		FRandomStream& Expected)
	{
		for (const FSkillDirectTargetResult& Direct : Result.DirectResults)
		{
			TestNotEqual(FString::Printf(TEXT("P50 %s: 직접 타격 Roll 있음"), Label), Direct.HitCheckResult.Roll, 0);
			TestEqual(FString::Printf(TEXT("P50 %s: 기대 난수열 순서"), Label), Direct.HitCheckResult.Roll,
				Expected.RandRange(1, 1000));
			for (const FStatusEffectApplyResult& Effect : Direct.StatusEffectResults)
			{
				if (Effect.bFractureRolled) { Expected.FRand(); }
				if (Effect.bBleedingRolled) { Expected.FRand(); }
			}
		}
	};

	// TC08: 같은 Seed 2회는 같은 결과, 대상 속도 반영 68.5
	{
		FSkillExecutionResult Results[2];
		bool bExecuted = true;
		for (FSkillExecutionResult& Result : Results)
		{
			const FP50Battle Battle = StartBattle(TEXT("TC08"));
			bExecuted &= Battle.Runtime && TestTrue(TEXT("P50 TC08 스킬 실행"), Battle.Runtime->ExecuteSkill(MakeRequest(Battle), Result));
		}
		if (bExecuted && TestEqual(TEXT("P50 TC08 첫 실행 직접 타격 1개"), Results[0].DirectResults.Num(), 1)
			&& TestEqual(TEXT("P50 TC08 둘째 실행 직접 타격 1개"), Results[1].DirectResults.Num(), 1))
		{
			const FHitCheckResult& First = Results[0].DirectResults[0].HitCheckResult;
			const FHitCheckResult& Second = Results[1].DirectResults[0].HitCheckResult;
			TestEqual(TEXT("P50 TC08 실제 적중률 68.5 (대상 속도 반영)"), First.HitChance, 68.5f);
			TestEqual(TEXT("P50 TC08 같은 적중률"), Second.HitChance, First.HitChance);
			TestEqual(TEXT("P50 TC08 같은 Roll"), Second.Roll, First.Roll);
			TestEqual(TEXT("P50 TC08 같은 적중 여부"), Second.bHit, First.bHit);
			TestEqual(TEXT("P50 TC08 적중 여부는 Roll과 685 비교"), First.bHit, First.Roll <= 685);
			FRandomStream Expected = MakeExpectedStream();
			TestEqual(TEXT("P50 TC08 Roll은 기대 난수열 첫 값"), First.Roll, Expected.RandRange(1, 1000));
		}
	}

	// TC02 실제 실행: 요청의 명중 보정 +5가 판정 입력까지 연결되어 73.5가 된다
	{
		const FP50Battle Battle = StartBattle(TEXT("TC02 실행"));
		FSkillExecutionRequest Request = MakeRequest(Battle);
		Request.ConditionalAccuracyBonus = 5.0f;
		FSkillExecutionResult Result;
		if (Battle.Runtime && TestTrue(TEXT("P50 TC02 보정 요청 실행"), Battle.Runtime->ExecuteSkill(Request, Result))
			&& TestEqual(TEXT("P50 TC02 보정 요청 직접 타격 1개"), Result.DirectResults.Num(), 1))
		{
			TestEqual(TEXT("P50 TC02 실제 적중률 73.5 (명중 보정 연결)"),
				Result.DirectResults[0].HitCheckResult.HitChance, 73.5f);
		}
	}

	// 회귀: 명중 보정 NaN·음수 요청은 AP·난수 소비 전에 거절
	{
		const FP50Battle Battle = StartBattle(TEXT("회귀"));
		if (Battle.Runtime)
		{
			for (const float BadBonus : {std::numeric_limits<float>::quiet_NaN(), -1.0f,
				std::numeric_limits<float>::infinity()})
			{
				FSkillExecutionRequest Request = MakeRequest(Battle);
				Request.ConditionalAccuracyBonus = BadBonus;
				TestEqual(TEXT("P50 잘못된 명중 보정 사전 조회 거절"), Battle.Runtime->CanExecuteSkill(Request),
					ESkillExecutionFailure::InvalidRequest);
				FSkillExecutionResult Rejected;
				TestFalse(TEXT("P50 잘못된 명중 보정 실행 거절"), Battle.Runtime->ExecuteSkill(Request, Rejected));
				TestEqual(TEXT("P50 잘못된 명중 보정 실패 이유"), Rejected.Failure, ESkillExecutionFailure::InvalidRequest);
			}
			FBattleUnitRuntime AttackerView;
			if (TestTrue(TEXT("P50 거절 뒤 공격자 조회"), Battle.Runtime->GetUnitRuntime(Battle.AttackerId, AttackerView)))
			{
				TestEqual(TEXT("P50 거절 AP 불변"), AttackerView.CurrentActionPoints, 10);
			}
			FSkillExecutionResult Valid;
			if (TestTrue(TEXT("P50 거절 뒤 정상 실행"), Battle.Runtime->ExecuteSkill(MakeRequest(Battle), Valid))
				&& TestEqual(TEXT("P50 거절 뒤 직접 타격 1개"), Valid.DirectResults.Num(), 1))
			{
				FRandomStream Expected = MakeExpectedStream();
				TestEqual(TEXT("P50 거절은 난수 미소비"), Valid.DirectResults[0].HitCheckResult.Roll,
					Expected.RandRange(1, 1000));
			}
		}
	}

	// TC09: 3타 공격은 타격마다 독립 판정 3회
	Skill->UsageParts.PartIds = {HandIds[0], HandIds[1], HandIds[2]};
	Skill->UsageParts.bUseRemainingPartCountAsHitCount = true;
	{
		const FP50Battle Battle = StartBattle(TEXT("TC09"));
		FSkillExecutionResult Result;
		if (Battle.Runtime && TestTrue(TEXT("P50 TC09 3타 실행"), Battle.Runtime->ExecuteSkill(MakeRequest(Battle), Result))
			&& TestEqual(TEXT("P50 TC09 직접 타격 3개"), Result.DirectResults.Num(), 3))
		{
			FRandomStream Expected = MakeExpectedStream();
			CheckRollSequence(TEXT("TC09"), Result, Expected);
			for (const FSkillDirectTargetResult& Direct : Result.DirectResults)
			{
				TestEqual(TEXT("P50 TC09 타격마다 같은 적중률"), Direct.HitCheckResult.HitChance, 68.5f);
			}
		}
	}

	// TC10: 분산 피해가 생겨도 명중 판정은 직접 타격 수만큼만
	// 분산 몫이 0으로 버려지지 않게 직접 피해를 키우고, 적중을 보장한다(필중도 명중 Roll은 소비한다).
	Skill->bAlwaysHits = true;
	Skill->BaseDamage = 100.0f;
	{
		const FP50Battle Battle = StartBattle(TEXT("TC10"));
		FSkillExecutionResult Result;
		if (Battle.Runtime && TestTrue(TEXT("P50 TC10 대상 손상 준비"),
				Battle.Runtime->SetPartState(Battle.TargetId, RootId, EPartState::Damaged))
			&& TestTrue(TEXT("P50 TC10 실행"), Battle.Runtime->ExecuteSkill(MakeRequest(Battle), Result))
			&& TestEqual(TEXT("P50 TC10 직접 타격 3개"), Result.DirectResults.Num(), 3))
		{
			int32 DispersionCount = 0;
			for (const FSecondaryDamageResult& Secondary : Result.SecondaryResults)
			{
				DispersionCount += Secondary.DamageType != ESecondaryDamageType::Connected ? 1 : 0;
			}
			TestTrue(TEXT("P50 TC10 분산 피해 발생"), DispersionCount > 0);
			FRandomStream Expected = MakeExpectedStream();
			CheckRollSequence(TEXT("TC10"), Result, Expected);
			FSkillExecutionResult Next;
			if (TestTrue(TEXT("P50 TC10 다음 실행"), Battle.Runtime->ExecuteSkill(MakeRequest(Battle), Next))
				&& TestTrue(TEXT("P50 TC10 다음 실행 직접 타격 있음"), Next.DirectResults.Num() > 0))
			{
				TestEqual(TEXT("P50 TC10 다음 Roll은 기대 난수열의 다음 값 (분산은 난수 미소비)"),
					Next.DirectResults[0].HitCheckResult.Roll, Expected.RandRange(1, 1000));
			}
		}
	}
	return true;
}
#endif
