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

// 행동 시작 때 고정하는 가지 판정. 배율은 백분율(100 = 보정 없음).
struct FGajiActionPlan
{
	bool bFocusBloom = false;
	bool bSwitchAction = false;
	EGajiBloomKind BloomKind = EGajiBloomKind::None;
	int32 AccuracyBonus = 0;
	int32 AccumulationPercent = 100;
	int32 DispersionPercent = 100;
};

// 동기 호출에만 존재한다. 실제 전투 상태나 난수 원본을 소유하지 않는다.
struct FSkillExecutionContext
{
	FBattleActionRequest ActionRequest;
	FGajiActionPlan Gaji;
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

	// 행동 순서·회피에 쓰는 기본 속도. 정의 원본에 전환 잎 보정을 더한다.
	float GetBattleSpeed(const FBattleUnitRuntime& Unit)
	{
		return Unit.Definition->Speed + Unit.GajiEffects.SwitchSpeedBonus;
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

	// 음수가 아닌 값의 정수 나눗셈이므로 결과는 버림이다. 호출자가 int32 범위를 검사한다.
	int64 ApplyBloomPercent(const int32 Value, const int32 Percent)
	{
		return static_cast<int64>(Value) * Percent / 100;
	}

	bool IsValidGajiEffects(const FGajiCombatEffects& Effects)
	{
		const bool bFocus = Effects.FocusDefenseBonus > 0 || Effects.FocusAccuracyBonus > 0 || Effects.FocusBloomPercent > 0;
		const bool bSwitch = Effects.SwitchSpeedBonus > 0 || Effects.SwitchAccuracyBonus > 0 || Effects.SwitchBloomPercent > 0;
		return Effects.FocusDefenseBonus >= 0 && Effects.SwitchSpeedBonus >= 0
			&& Effects.FocusAccuracyBonus >= 0 && Effects.FocusBloomPercent >= 0
			&& Effects.FocusBloomTriggerCount >= 0 && Effects.SwitchAccuracyBonus >= 0 && Effects.SwitchBloomPercent >= 0
			&& (Effects.FocusBloomPercent == 0 || Effects.FocusBloomPercent >= 100)
			&& (Effects.SwitchBloomPercent == 0 || Effects.SwitchBloomPercent >= 100)
			&& (Effects.FocusBloomPercent == 0 || Effects.FocusBloomTriggerCount >= 1)
			&& !(bFocus && bSwitch);
	}

	// 행동 시작 규칙. 상태를 바꾸지 않는다.
	FGajiActionPlan PlanGajiAction(const FGajiCombatEffects& Effects, const FGajiCombatState& State,
		const FGuid& TargetUnitId, const FName TargetPartId, const EPartState TargetPartState)
	{
		FGajiActionPlan Plan;
		const bool bSameFocus = State.FocusUnitId.IsValid() && State.FocusUnitId == TargetUnitId
			&& State.FocusPartId == TargetPartId;
		const int32 Stack = bSameFocus ? State.FocusStack : 0;
		Plan.bFocusBloom = Effects.FocusBloomPercent > 0 && Stack == Effects.FocusBloomTriggerCount - 1;
		Plan.bSwitchAction = !State.LastUnitId.IsValid() || State.LastUnitId != TargetUnitId
			|| State.LastPartId != TargetPartId;
		Plan.AccuracyBonus = (bSameFocus && State.bFocusFruitReady ? Effects.FocusAccuracyBonus : 0)
			+ (Plan.bSwitchAction ? Effects.SwitchAccuracyBonus : 0);
		if (Plan.bFocusBloom)
		{
			const bool bDamaged = TargetPartState == EPartState::Damaged;
			Plan.BloomKind = bDamaged ? EGajiBloomKind::FocusDispersion : EGajiBloomKind::FocusAccumulation;
			(bDamaged ? Plan.DispersionPercent : Plan.AccumulationPercent) = Effects.FocusBloomPercent;
		}
		else if (Plan.bSwitchAction && Effects.SwitchBloomPercent > 0)
		{
			Plan.BloomKind = EGajiBloomKind::Switch;
			Plan.AccumulationPercent = Effects.SwitchBloomPercent;
		}
		return Plan;
	}

	// 행동 종료 규칙. 주 부위 직접 명중이 있을 때만 이번 꽃 종류를 돌려준다.
	EGajiBloomKind FinishGajiAction(FGajiCombatState& State, const FGajiCombatEffects& Effects,
		const FGajiActionPlan& Plan, const FGuid& TargetUnitId, const FName TargetPartId, const bool bPrimaryHit)
	{
		if (State.FocusUnitId != TargetUnitId || State.FocusPartId != TargetPartId)
		{
			State.FocusUnitId = TargetUnitId;
			State.FocusPartId = TargetPartId;
			State.FocusStack = 0;
			State.bFocusFruitReady = false;
		}
		State.LastUnitId = TargetUnitId;
		State.LastPartId = TargetPartId;
		if (!bPrimaryHit)
		{
			return EGajiBloomKind::None;
		}
		State.bFocusFruitReady = true;
		if (Plan.bFocusBloom)
		{
			State.FocusStack = 0;
			++State.FocusBloomActivations;
		}
		else if (Effects.FocusBloomPercent > 0)
		{
			++State.FocusStack;
		}
		if (Plan.BloomKind == EGajiBloomKind::Switch)
		{
			++State.SwitchBloomActivations;
		}
		return Plan.BloomKind;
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
		UBattleRuntime::CollectTargetPartIds(*Target, Request.TargetPartId, OutContext.TargetMode,
			OutContext.TargetPartIds);
		const bool bHasUnprotectedTarget = OutContext.TargetPartIds.ContainsByPredicate([Target](FName PartId)
		{
			return !Target->FindPart(PartId)->bProtected;
		});
		return bHasUnprotectedTarget ? ESkillExecutionFailure::None : ESkillExecutionFailure::Protected;
	}
}
void UBattleRuntime::CollectTargetPartIds(const FBattleUnitRuntime& Target, const FName TargetPartId,
	const ESkillTargetMode Mode, TArray<FName>& OutPartIds)
{
	OutPartIds.Reset();
	const FPartRuntime* TargetPart = Target.FindPart(TargetPartId);
	const FPartDefinition* TargetPartDefinition = Target.Definition
		? Target.Definition->FindPartDefinition(TargetPartId) : nullptr;
	if (!TargetPart || !TargetPartDefinition || TargetPart->State == EPartState::Severed)
	{
		return;
	}
	for (const FPartDefinition& DefinitionPart : Target.Definition->Parts)
	{
		const FPartRuntime* Part = Target.FindPart(DefinitionPart.PartId);
		if (!Part || Part->State == EPartState::Severed)
		{
			continue;
		}
		if (Mode == ESkillTargetMode::All
			|| (Mode == ESkillTargetMode::Horizontal && DefinitionPart.HorizontalLayer == TargetPartDefinition->HorizontalLayer)
			|| ((Mode == ESkillTargetMode::Single || Mode == ESkillTargetMode::Connected)
				&& Part->PartId == TargetPartId))
		{
			OutPartIds.Add(Part->PartId);
		}
	}
	OutPartIds.Sort(FNameLexicalLess());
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
			|| !IsValidGajiEffects(Participant.GajiEffects)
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
		FindMutableUnitRuntime(Participant.CharacterId)->GajiEffects = Participant.GajiEffects;
	}

	for (const FBattleParticipantInput& Participant : EnemyParticipants)
	{
		const FGuid UnitInstanceId = IsValidGajiEffects(Participant.GajiEffects)
			? CreateEnemyRuntime(Participant.Definition, Participant.StageState, FEquipmentSnapshot()) : FGuid();
		if (!UnitInstanceId.IsValid())
		{
			Reset();
			return false;
		}
		FindMutableUnitRuntime(UnitInstanceId)->GajiEffects = Participant.GajiEffects;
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
			Entry.BaseSpeed = GetBattleSpeed(Unit);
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
		ClearLostGajiFocus();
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
		ClearLostGajiFocus();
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
	if (State == EPartState::Severed)
	{
		ClearLostGajiFocus();
	}
	if (PreviousState != State)
	{
		OnPartStateChanged.Broadcast(UnitInstanceId, PartId, State);
	}
	return true;
}

void UBattleRuntime::ClearLostGajiFocus()
{
	for (TArray<FBattleUnitRuntime>* Units : {&Allies, &Enemies})
	{
		for (FBattleUnitRuntime& Unit : *Units)
		{
			FGajiCombatState& State = Unit.GajiState;
			const FBattleUnitRuntime* Target = State.FocusUnitId.IsValid() ? FindUnitRuntime(State.FocusUnitId) : nullptr;
			const FPartRuntime* Part = Target ? Target->FindPart(State.FocusPartId) : nullptr;
			// 미리 계산 Runtime에는 대상 유닛만 있으므로 못 찾은 대상은 소멸로 보지 않는다.
			if (Target && (Target->IsDead() || (Part && Part->State == EPartState::Severed)))
			{
				State.FocusUnitId.Invalidate();
				State.FocusPartId = NAME_None;
				State.FocusStack = 0;
				State.bFocusFruitReady = false;
			}
		}
	}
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
	OutContext.Gaji = PlanGajiAction(Actor->GajiEffects, Actor->GajiState, Request.TargetUnitInstanceId,
		Request.TargetPartId, Target->FindPart(Request.TargetPartId)->State);
	// 꽃 누적 배율은 타격 파괴 누적에만 적용한다.
	const int32 AccumulationPercent = OutContext.AttackType == EAttackType::Blunt
		? OutContext.Gaji.AccumulationPercent : 100;
	for (int32 HitIndex = 0; HitIndex < OutContext.BodyStateResult.HitCount; ++HitIndex)
	{
		for (const FName PartId : OutContext.TargetPartIds)
		{
			FPlannedDirectTarget& Planned = OutContext.DirectTargets.AddDefaulted_GetRef();
			FSkillDirectTargetResult& TargetResult = Planned.Result;
			TargetResult.HitIndex = HitIndex;
			TargetResult.TargetUnitInstanceId = Request.TargetUnitInstanceId;
			TargetResult.TargetPartId = PartId;
			const bool bPrimary = PartId == Request.TargetPartId;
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
				: Defense + Target->EquipmentSnapshot.ArmorDefenseModifiers.FindRef(PartId)
					+ Target->GajiEffects.FocusDefenseBonus;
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
				const int64 AfterDamage = static_cast<int64>(*Accumulation)
					+ ApplyBloomPercent(Damage.FinalDamage, bPrimary ? AccumulationPercent : 100);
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
			HitInput.TargetSpeed = GetBattleSpeed(*Target);
			HitInput.PartEvasionModifier = Definition->PartEvasionModifier;
			HitInput.ConditionalAccuracyBonus = Request.ConditionalAccuracyBonus
				+ (bPrimary ? OutContext.Gaji.AccuracyBonus : 0);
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
			TargetResult.bGajiBloomApplied = bPrimary && OutContext.Gaji.BloomKind != EGajiBloomKind::None;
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
				if (!FBattleDamageCalculator::CalculateSecondaryDamage(SecondaryInput, Allocations))
				{
					return ESkillExecutionFailure::InvalidRequest;
				}
				// 집중 꽃 분산: 나눈 몫마다 배율 → 버림. 받는 HP 상한은 ApplySecondaryDamage가 건다.
				for (FSecondaryDamageAllocation& Allocation : Allocations)
				{
					const int64 Amplified = ApplyBloomPercent(Allocation.AllocatedDamage,
						bDispersion && bPrimary ? OutContext.Gaji.DispersionPercent : 100);
					if (Amplified > MAX_int32)
					{
						return ESkillExecutionFailure::InvalidRequest;
					}
					Allocation.AllocatedDamage = static_cast<int32>(Amplified);
				}
				if (!Preview->ApplySecondaryDamage(Request.TargetUnitInstanceId, Allocations, SecondaryResults))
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
			// 이 타격으로 적이 죽어 Presentation 연결이 끊기기 전에 알린다.
			if (TargetResult.bGajiBloomApplied)
			{
				OnGajiBloomHit.Broadcast(TargetResult.TargetUnitInstanceId, TargetResult.TargetPartId, Context.Gaji.BloomKind);
			}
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
	const bool bPrimaryHit = OutResult.DirectResults.ContainsByPredicate([&Request](const FSkillDirectTargetResult& Direct)
	{
		return Direct.TargetPartId == Request.TargetPartId && Direct.Outcome == ESkillTargetOutcome::Hit;
	});
	FBattleUnitRuntime* GajiActor = FindMutableUnitRuntime(Request.UnitInstanceId);
	OutResult.GajiBloom = FinishGajiAction(GajiActor->GajiState, GajiActor->GajiEffects, Context.Gaji,
		Request.TargetUnitInstanceId, Request.TargetPartId, bPrimaryHit);
	// 이번 공격이 집중 부위를 절단했거나 대상을 죽였으면 갱신한 집중 상태를 다시 비운다.
	ClearLostGajiFocus();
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
#include "Algo/Count.h"
#include "Misc/AutomationTest.h"
#include "Equipment/EquipmentDefinition.h"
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGajiActionRulesTest, "ProjectTAL.P51.GajiActionRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGajiActionRulesTest::RunTest(const FString& Parameters)
{
	// 정밀도: 정수 백분율 곱한 뒤 버림
	TestEqual(TEXT("P51 18×140% = 25"), ApplyBloomPercent(18, 140), int64(25));
	TestEqual(TEXT("P51 5×140% = 7"), ApplyBloomPercent(5, 140), int64(7));
	TestEqual(TEXT("P51 18×200% = 36"), ApplyBloomPercent(18, 200), int64(36));
	TestEqual(TEXT("P51 15×200% = 30"), ApplyBloomPercent(15, 200), int64(30));
	TestEqual(TEXT("P51 18×100% = 18"), ApplyBloomPercent(18, 100), int64(18));

	FGajiCombatEffects Focus;
	Focus.FocusAccuracyBonus = 5;
	Focus.FocusBloomPercent = 200;
	Focus.FocusBloomTriggerCount = 3;
	FGajiCombatEffects Switch;
	Switch.SwitchAccuracyBonus = 5;
	Switch.SwitchBloomPercent = 140;
	const FGuid EnemyA = FGuid::NewGuid();
	const FGuid EnemyB = FGuid::NewGuid();
	const FName PartA(TEXT("PartA"));
	const FName PartB(TEXT("PartB"));
	const FName PartC(TEXT("PartC"));

	struct FActResult
	{
		FGajiActionPlan Plan;
		EGajiBloomKind Kind = EGajiBloomKind::None;
	};
	// 행동 하나: 시작 규칙 → 종료 규칙
	const auto Act = [](FGajiCombatState& State, const FGajiCombatEffects& Effects, const FGuid& Unit,
		const FName Part, const bool bHit, const EPartState PartState = EPartState::Normal)
	{
		FActResult Result;
		Result.Plan = PlanGajiAction(Effects, State, Unit, Part, PartState);
		Result.Kind = FinishGajiAction(State, Effects, Result.Plan, Unit, Part, bHit);
		return Result;
	};

	// TC-04: 스택 1에서 전부 빗나가면 유지. 발동 행동이 빗나가면 스택 2가 남아 다시 발동 행동이 된다.
	{
		FGajiCombatState State;
		FActResult R = Act(State, Focus, EnemyA, PartA, true);
		TestEqual(TEXT("P51 TC04 첫 행동 열매 보정 0"), R.Plan.AccuracyBonus, 0);
		TestEqual(TEXT("P51 TC04 첫 명중 뒤 스택 1"), State.FocusStack, 1);
		TestTrue(TEXT("P51 TC04 첫 명중 뒤 열매 조건"), State.bFocusFruitReady);
		R = Act(State, Focus, EnemyA, PartA, false);
		TestEqual(TEXT("P51 TC04 열매 보정 +5"), R.Plan.AccuracyBonus, 5);
		TestEqual(TEXT("P51 TC04 전부 빗나감 스택 1 유지"), State.FocusStack, 1);
		TestTrue(TEXT("P51 TC04 전부 빗나감 열매 조건 유지"), State.bFocusFruitReady);
		TestEqual(TEXT("P51 TC04 빗나감 꽃 없음"), R.Kind, EGajiBloomKind::None);
		Act(State, Focus, EnemyA, PartA, true);
		TestEqual(TEXT("P51 TC04 두 번째 명중 스택 2"), State.FocusStack, 2);
		R = Act(State, Focus, EnemyA, PartA, false);
		TestTrue(TEXT("P51 TC04 스택 2는 발동 행동"), R.Plan.bFocusBloom);
		TestEqual(TEXT("P51 TC04 발동 행동 누적 200%"), R.Plan.AccumulationPercent, 200);
		TestEqual(TEXT("P51 TC04 발동 빗나감 꽃 없음"), R.Kind, EGajiBloomKind::None);
		TestEqual(TEXT("P51 TC04 발동 빗나감 스택 2 유지"), State.FocusStack, 2);
		TestEqual(TEXT("P51 TC04 발동 빗나감 집계 없음"), State.FocusBloomActivations, 0);
		R = Act(State, Focus, EnemyA, PartA, true, EPartState::Damaged);
		TestTrue(TEXT("P51 손상 부위 재발동"), R.Plan.bFocusBloom);
		TestEqual(TEXT("P51 손상 부위 발동은 분산"), R.Kind, EGajiBloomKind::FocusDispersion);
		TestEqual(TEXT("P51 손상 부위 분산 200%"), R.Plan.DispersionPercent, 200);
		TestEqual(TEXT("P51 손상 부위 누적 100%"), R.Plan.AccumulationPercent, 100);
		TestEqual(TEXT("P51 발동 명중 뒤 스택 0"), State.FocusStack, 0);
		TestEqual(TEXT("P51 발동 집계 1"), State.FocusBloomActivations, 1);
		R = Act(State, Focus, EnemyA, PartA, true);
		TestFalse(TEXT("P51 재축적 첫 행동은 발동 아님"), R.Plan.bFocusBloom);
		TestEqual(TEXT("P51 재축적 스택 1"), State.FocusStack, 1);
	}

	// 무력화 부위 발동은 누적 보상
	{
		FGajiCombatState State;
		Act(State, Focus, EnemyA, PartA, true);
		Act(State, Focus, EnemyA, PartA, true);
		const FActResult R = Act(State, Focus, EnemyA, PartA, true, EPartState::Disabled);
		TestEqual(TEXT("P51 무력화 부위 발동은 누적"), R.Kind, EGajiBloomKind::FocusAccumulation);
		TestEqual(TEXT("P51 무력화 부위 분산 100%"), R.Plan.DispersionPercent, 100);
	}

	// TC-06: 스택 2에서 다른 부위 → 스택 0 후 새 부위 1. 다른 적 같은 부위도 다른 표적.
	{
		FGajiCombatState State;
		Act(State, Focus, EnemyA, PartA, true);
		Act(State, Focus, EnemyA, PartA, true);
		FActResult R = Act(State, Focus, EnemyA, PartB, true);
		TestFalse(TEXT("P51 TC06 다른 부위는 발동 아님"), R.Plan.bFocusBloom);
		TestEqual(TEXT("P51 TC06 다른 부위 열매 보정 0"), R.Plan.AccuracyBonus, 0);
		TestEqual(TEXT("P51 TC06 새 부위 스택 1"), State.FocusStack, 1);
		TestEqual(TEXT("P51 TC06 집중 부위 B"), State.FocusPartId, PartB);
		R = Act(State, Focus, EnemyB, PartB, true);
		TestEqual(TEXT("P51 TC06 다른 적 같은 부위 열매 보정 0"), R.Plan.AccuracyBonus, 0);
		TestEqual(TEXT("P51 TC06 다른 적 스택 1"), State.FocusStack, 1);
		TestEqual(TEXT("P51 TC06 집중 대상 적 B"), State.FocusUnitId, EnemyB);
	}

	// 꽃 없이 열매만: 스택은 0 유지, 열매 보정만 적용
	{
		FGajiCombatEffects FruitOnly;
		FruitOnly.FocusAccuracyBonus = 5;
		FGajiCombatState State;
		Act(State, FruitOnly, EnemyA, PartA, true);
		const FActResult R = Act(State, FruitOnly, EnemyA, PartA, true);
		Act(State, FruitOnly, EnemyA, PartA, true);
		TestEqual(TEXT("P51 열매만 보정 +5"), R.Plan.AccuracyBonus, 5);
		TestEqual(TEXT("P51 열매만 꽃 없음"), R.Kind, EGajiBloomKind::None);
		TestEqual(TEXT("P51 열매만 스택 0"), State.FocusStack, 0);
		TestEqual(TEXT("P51 열매만 발동 집계 0"), State.FocusBloomActivations, 0);
	}

	// TC-12: A→B→A 세 번 모두 전환
	{
		FGajiCombatState State;
		for (const FName Part : {PartA, PartB, PartA})
		{
			const FActResult R = Act(State, Switch, EnemyA, Part, true);
			TestTrue(TEXT("P51 TC12 전환 행동"), R.Plan.bSwitchAction);
			TestEqual(TEXT("P51 TC12 명중 +5"), R.Plan.AccuracyBonus, 5);
			TestEqual(TEXT("P51 TC12 누적 140%"), R.Plan.AccumulationPercent, 140);
			TestEqual(TEXT("P51 TC12 전환 꽃"), R.Kind, EGajiBloomKind::Switch);
		}
		TestEqual(TEXT("P51 TC12 전환 집계 3"), State.SwitchBloomActivations, 3);
	}

	// TC-13: 적1 머리 → 적2 머리
	{
		FGajiCombatState State;
		Act(State, Switch, EnemyA, PartA, true);
		const FActResult R = Act(State, Switch, EnemyB, PartA, true);
		TestTrue(TEXT("P51 TC13 다른 적 같은 부위는 전환"), R.Plan.bSwitchAction);
		TestEqual(TEXT("P51 TC13 누적 140%"), R.Plan.AccumulationPercent, 140);
	}

	// TC-14: B 전부 빗나감 → B는 미적용 / B 빗나감 → C → B는 둘 다 적용
	{
		FGajiCombatState State;
		Act(State, Switch, EnemyA, PartA, true);
		FActResult R = Act(State, Switch, EnemyA, PartB, false);
		TestTrue(TEXT("P51 TC14 B 첫 공격은 전환"), R.Plan.bSwitchAction);
		TestEqual(TEXT("P51 TC14 B 빗나감 꽃 없음"), R.Kind, EGajiBloomKind::None);
		TestEqual(TEXT("P51 TC14 빗나간 전환은 집계 안 함"), State.SwitchBloomActivations, 1);
		TestEqual(TEXT("P51 TC14 빗나가도 직전 표적 B"), State.LastPartId, PartB);
		R = Act(State, Switch, EnemyA, PartB, true);
		TestFalse(TEXT("P51 TC14 B→B 전환 아님"), R.Plan.bSwitchAction);
		TestEqual(TEXT("P51 TC14 B→B 명중 보정 0"), R.Plan.AccuracyBonus, 0);
		TestEqual(TEXT("P51 TC14 B→B 누적 100%"), R.Plan.AccumulationPercent, 100);
		TestEqual(TEXT("P51 TC14 B→B 꽃 없음"), R.Kind, EGajiBloomKind::None);
	}
	{
		FGajiCombatState State;
		Act(State, Switch, EnemyA, PartA, true);
		Act(State, Switch, EnemyA, PartB, false);
		const FActResult C = Act(State, Switch, EnemyA, PartC, true);
		const FActResult B = Act(State, Switch, EnemyA, PartB, true);
		TestEqual(TEXT("P51 TC14 C 적용"), C.Kind, EGajiBloomKind::Switch);
		TestEqual(TEXT("P51 TC14 C 다음 B 적용"), B.Kind, EGajiBloomKind::Switch);
		TestEqual(TEXT("P51 TC14 C 다음 B 명중 +5"), B.Plan.AccuracyBonus, 5);
		TestEqual(TEXT("P51 TC14 집계 A·C·B 3"), State.SwitchBloomActivations, 3);
	}

	// TC-16: 집중 상태가 비어도 직전 표적은 남고, 다른 부위 공격은 전환(+5·140%)
	{
		FGajiCombatState State;
		Act(State, Switch, EnemyA, PartA, true);
		State.FocusUnitId.Invalidate();
		State.FocusPartId = NAME_None;
		TestEqual(TEXT("P51 TC16 직전 표적 A 유지"), State.LastPartId, PartA);
		const FActResult R = Act(State, Switch, EnemyA, PartB, true);
		TestEqual(TEXT("P51 TC16 다음 공격 명중 +5"), R.Plan.AccuracyBonus, 5);
		TestEqual(TEXT("P51 TC16 다음 공격 누적 140%"), R.Plan.AccumulationPercent, 140);
	}

	// 전환 열매만: 명중 +5, 누적·집계 없음
	{
		FGajiCombatEffects FruitOnly;
		FruitOnly.SwitchAccuracyBonus = 5;
		FGajiCombatState State;
		const FActResult R = Act(State, FruitOnly, EnemyA, PartA, true);
		TestEqual(TEXT("P51 전환 열매만 +5"), R.Plan.AccuracyBonus, 5);
		TestEqual(TEXT("P51 전환 열매만 누적 100%"), R.Plan.AccumulationPercent, 100);
		TestEqual(TEXT("P51 전환 열매만 꽃 없음"), R.Kind, EGajiBloomKind::None);
		TestEqual(TEXT("P51 전환 열매만 집계 0"), State.SwitchBloomActivations, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGajiBloomExecutionTest, "ProjectTAL.P51.GajiBloomExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGajiBloomExecutionTest::RunTest(const FString& Parameters)
{
	// 공격자는 적(무기 조건 없음) 명중 82. 대상은 아군 회피 8·속도 11 → 기본 적중률 68.5.
	// 기본 대상은 방어 10이라 피해 20 → 직접 18. 부위 HP 10000, 타격 저항 72, 참격 저항 20.
	const FName RootId(TEXT("Root"));
	const FName ChildId(TEXT("Child"));
	const FName Child2Id(TEXT("Child2"));
	const FName HandIds[3] = {TEXT("HandA"), TEXT("HandB"), TEXT("HandC")};
	const auto MakePart = [](const FName PartId, const TArray<FName>& ConnectedPartIds)
	{
		FPartDefinition Part;
		Part.PartId = PartId;
		Part.DisplayName = FText::FromName(PartId);
		Part.MaxHP = 10000;
		Part.ConnectedPartIds = ConnectedPartIds;
		Part.AttackTypes.FindChecked(EAttackType::Blunt).bCanDestroy = true;
		Part.AttackTypes.FindChecked(EAttackType::Blunt).DestructionResistance = 72;
		Part.AttackTypes.FindChecked(EAttackType::Slash).bCanDestroy = true;
		Part.AttackTypes.FindChecked(EAttackType::Slash).DestructionResistance = 20;
		return Part;
	};
	UUnitDefinition* Attacker = NewObject<UUnitDefinition>();
	Attacker->MaxTotalHP = 100000;
	Attacker->Speed = 100.0f;
	Attacker->Accuracy = 82.0f;
	Attacker->bUsesActionPoints = true;
	Attacker->MaxActionPoints = 50;
	Attacker->InitialActionPoints = 50;
	for (const FName HandId : HandIds)
	{
		Attacker->Parts.Add(MakePart(HandId, {}));
	}
	Attacker->InitialTargetPartId = HandIds[0];
	Attacker->Guard.PartId = HandIds[0];
	Attacker->Guard.BaseDamageReduction = 0.5f;
	const auto MakeTarget = [&](const float Defense, const TArray<FName>& ChildIds)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = 100000;
		Unit->Speed = 11.0f;
		Unit->EvasionRate = 8.0f;
		Unit->Defense = Defense;
		Unit->bUsesActionPoints = true;
		Unit->MaxActionPoints = 10;
		Unit->InitialActionPoints = 10;
		Unit->Parts.Add(MakePart(RootId, ChildIds));
		for (const FName ChildPartId : ChildIds)
		{
			Unit->Parts.Add(MakePart(ChildPartId, {RootId}));
		}
		Unit->InitialTargetPartId = RootId;
		return Unit;
	};
	UUnitDefinition* Target = MakeTarget(10.0f, {ChildId});
	UUnitDefinition* Target20 = MakeTarget(0.0f, {ChildId});
	UUnitDefinition* TargetTwo = MakeTarget(0.0f, {ChildId, Child2Id});

	const auto MakeSkill = [&](const TCHAR* SkillId, const EAttackType AttackType, const bool bAlwaysHits,
		const int32 HitCount, const ESkillTargetMode TargetMode)
	{
		USkillDefinition* Skill = NewObject<USkillDefinition>();
		Skill->SkillId = SkillId;
		Skill->DisplayName = FText::FromString(SkillId);
		Skill->AttackType = AttackType;
		Skill->BaseDamage = 20.0f;
		Skill->ActionPointCost = 1;
		Skill->bAlwaysHits = bAlwaysHits;
		Skill->TargetMode = TargetMode;
		for (int32 Index = 0; Index < HitCount; ++Index)
		{
			Skill->UsageParts.PartIds.Add(HandIds[Index]);
		}
		Skill->UsageParts.bUseRemainingPartCountAsHitCount = HitCount > 1;
		return Skill;
	};
	USkillDefinition* BluntHit = MakeSkill(TEXT("P51BluntHit"), EAttackType::Blunt, true, 1, ESkillTargetMode::Single);
	USkillDefinition* BluntRoll = MakeSkill(TEXT("P51BluntRoll"), EAttackType::Blunt, false, 1, ESkillTargetMode::Single);
	USkillDefinition* Blunt3 = MakeSkill(TEXT("P51Blunt3"), EAttackType::Blunt, true, 3, ESkillTargetMode::Single);
	USkillDefinition* SlashHit = MakeSkill(TEXT("P51SlashHit"), EAttackType::Slash, true, 1, ESkillTargetMode::Single);
	USkillDefinition* AllHit = MakeSkill(TEXT("P51AllHit"), EAttackType::Blunt, true, 1, ESkillTargetMode::All);
	USkillDefinition* AllRoll = MakeSkill(TEXT("P51AllRoll"), EAttackType::Blunt, false, 1, ESkillTargetMode::All);

	FGajiCombatEffects Focus;
	Focus.FocusAccuracyBonus = 5;
	Focus.FocusBloomPercent = 200;
	Focus.FocusBloomTriggerCount = 3;
	FGajiCombatEffects Switch;
	Switch.SwitchAccuracyBonus = 5;
	Switch.SwitchBloomPercent = 140;

	struct FP51Battle
	{
		UBattleRuntime* Runtime = nullptr;
		FGuid AttackerId;
		FGuid TargetId;
		int32 Round = 0;
	};
	const auto StartBattle = [&](const TCHAR* Label, const FGajiCombatEffects& Effects,
		UUnitDefinition* TargetDefinition, const int32 Seed)
	{
		FP51Battle Battle;
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Runtime);
		FBattleParticipantInput TargetInput;
		TargetInput.Definition = TargetDefinition;
		TargetInput.PartyEquipmentState = Party;
		TargetInput.CharacterId = FGuid::NewGuid();
		FBattleParticipantInput AttackerInput;
		AttackerInput.Definition = Attacker;
		AttackerInput.GajiEffects = Effects;
		FGuid ActiveId;
		if (!Party->RegisterCharacter(TargetInput.CharacterId, TargetDefinition)
			|| !Runtime->StartBattle({TargetInput}, {AttackerInput}, Seed)
			|| !Runtime->BeginCurrentActivation(ActiveId, Battle.Round))
		{
			AddError(FString::Printf(TEXT("P51 %s: 전투 시작 실패"), Label));
			return Battle;
		}
		Battle.AttackerId = Runtime->GetEnemies()[0].UnitInstanceId;
		Battle.TargetId = Runtime->GetAllies()[0].UnitInstanceId;
		if (TestEqual(FString::Printf(TEXT("P51 %s: 공격자가 먼저 행동"), Label), ActiveId, Battle.AttackerId))
		{
			Battle.Runtime = Runtime;
		}
		return Battle;
	};
	const auto Execute = [&](const FP51Battle& Battle, USkillDefinition* Skill, const FName PartId,
		FSkillExecutionResult& OutResult, const FString& Label)
	{
		FSkillExecutionRequest Request;
		Request.Skill = Skill;
		Request.UnitInstanceId = Battle.AttackerId;
		Request.ExpectedRoundNumber = Battle.Round;
		Request.TargetUnitInstanceId = Battle.TargetId;
		Request.TargetPartId = PartId;
		// TASK-53: 모든 실행에서 꽃 명중 알림 = 보정 타격 표시(bGajiBloomApplied) 수·종류·주 부위를 확인한다.
		TArray<TTuple<FGuid, FName, EGajiBloomKind>> BloomHits;
		const FDelegateHandle BloomHandle = Battle.Runtime->OnGajiBloomHit.AddLambda(
			[&BloomHits](const FGuid UnitId, const FName HitPartId, const EGajiBloomKind Kind)
			{
				BloomHits.Emplace(UnitId, HitPartId, Kind);
			});
		const bool bExecuted = TestTrue(FString::Printf(TEXT("P51 %s 실행"), *Label), Battle.Runtime->ExecuteSkill(Request, OutResult));
		Battle.Runtime->OnGajiBloomHit.Remove(BloomHandle);
		const int32 AppliedCount = Algo::CountIf(OutResult.DirectResults, [](const FSkillDirectTargetResult& Direct)
		{
			return Direct.bGajiBloomApplied;
		});
		TestEqual(FString::Printf(TEXT("P53 %s 꽃 알림 수 = 보정 타격 수"), *Label), BloomHits.Num(), AppliedCount);
		for (const TTuple<FGuid, FName, EGajiBloomKind>& Hit : BloomHits)
		{
			TestTrue(FString::Printf(TEXT("P53 %s 꽃 알림 대상·주 부위·종류"), *Label), Hit.Get<0>() == Battle.TargetId
				&& Hit.Get<1>() == PartId && Hit.Get<2>() == OutResult.GajiBloom);
		}
		return bExecuted;
	};
	const auto GetState = [](const FP51Battle& Battle)
	{
		FBattleUnitRuntime Unit;
		Battle.Runtime->GetUnitRuntime(Battle.AttackerId, Unit);
		return Unit.GajiState;
	};
	const auto GetPart = [](const FP51Battle& Battle, const FName PartId)
	{
		FPartRuntime Part;
		Battle.Runtime->GetPartRuntime(Battle.TargetId, PartId, Part);
		return Part;
	};
	const auto Accumulation = [](const FPartRuntime& Part, const EAttackType Type)
	{
		return Part.TypeAccumulations.FindRef(Type);
	};
	const auto FindDirect = [](const FSkillExecutionResult& Result, const FName PartId) -> const FSkillDirectTargetResult*
	{
		return Result.DirectResults.FindByPredicate([PartId](const FSkillDirectTargetResult& Direct)
		{
			return Direct.TargetPartId == PartId;
		});
	};
	const auto FindSecondary = [](const FSkillExecutionResult& Result, const FName PartId) -> const FSecondaryDamageResult*
	{
		return Result.SecondaryResults.FindByPredicate([PartId](const FSecondaryDamageResult& Secondary)
		{
			return Secondary.ReceiverPartId == PartId;
		});
	};
	// 공격자 비공격 행동 → 대상 차례 종료 → 다음 라운드 공격자 차례
	const auto PassTurn = [&](FP51Battle& Battle, const EBattleActionType Type, const TCHAR* Label)
	{
		FBattleActionRequest Request;
		Request.UnitInstanceId = Battle.AttackerId;
		Request.ExpectedRoundNumber = Battle.Round;
		Request.Type = Type;
		FActionCommitResult Commit;
		FGuid ActiveId;
		int32 TargetRound = 0;
		if (!TestTrue(FString::Printf(TEXT("P51 %s 비공격 행동"), Label), Battle.Runtime->ExecuteBasicAction(Request, Commit))
			|| !TestTrue(FString::Printf(TEXT("P51 %s 대상 차례 시작"), Label), Battle.Runtime->BeginCurrentActivation(ActiveId, TargetRound))
			|| !TestEqual(FString::Printf(TEXT("P51 %s 대상 차례"), Label), ActiveId, Battle.TargetId))
		{
			return false;
		}
		FBattleActionRequest End;
		End.UnitInstanceId = Battle.TargetId;
		End.ExpectedRoundNumber = TargetRound;
		End.Type = EBattleActionType::EndActivation;
		return TestTrue(FString::Printf(TEXT("P51 %s 대상 차례 종료"), Label), Battle.Runtime->ExecuteBasicAction(End, Commit))
			&& TestTrue(FString::Printf(TEXT("P51 %s 다음 라운드 시작"), Label), Battle.Runtime->BeginCurrentActivation(ActiveId, Battle.Round))
			&& TestEqual(FString::Printf(TEXT("P51 %s 공격자 차례"), Label), ActiveId, Battle.AttackerId);
	};
	const auto FindSeed = [](TFunctionRef<bool(FRandomStream&)> Predicate)
	{
		for (int32 Seed = 0; Seed < 100000; ++Seed)
		{
			FRandomStream Stream(Seed);
			if (Predicate(Stream))
			{
				return Seed;
			}
		}
		return int32(INDEX_NONE);
	};

	// TC-01·02·17: 집중 꽃, 손상 전 부위 4행동. 누적 18·36·72(발동 +36)·90, 직접 피해는 항상 18.
	{
		const FP51Battle Battle = StartBattle(TEXT("TC01"), Focus, Target, 51);
		const int32 ExpectedStack[4] = {1, 2, 0, 1};
		const int32 ExpectedAccumulation[4] = {18, 36, 72, 90};
		const EGajiBloomKind ExpectedKind[4] = {EGajiBloomKind::None, EGajiBloomKind::None,
			EGajiBloomKind::FocusAccumulation, EGajiBloomKind::None};
		const EPartState ExpectedState[4] = {EPartState::Normal, EPartState::Normal, EPartState::Normal, EPartState::Damaged};
		for (int32 Index = 0; Battle.Runtime && Index < 4; ++Index)
		{
			FSkillExecutionResult Result;
			if (!Execute(Battle, BluntHit, RootId, Result, FString::Printf(TEXT("TC01 %d번째"), Index + 1)))
			{
				break;
			}
			const FPartRuntime Root = GetPart(Battle, RootId);
			TestEqual(FString::Printf(TEXT("P51 TC01 %d번째 스택"), Index + 1), GetState(Battle).FocusStack, ExpectedStack[Index]);
			TestEqual(FString::Printf(TEXT("P51 TC01 %d번째 타격 누적"), Index + 1),
				Accumulation(Root, EAttackType::Blunt), ExpectedAccumulation[Index]);
			TestEqual(FString::Printf(TEXT("P51 TC01 %d번째 꽃"), Index + 1), Result.GajiBloom, ExpectedKind[Index]);
			TestEqual(FString::Printf(TEXT("P51 TC02 %d번째 부위 상태"), Index + 1), Root.State, ExpectedState[Index]);
			TestEqual(FString::Printf(TEXT("P51 TC17 %d번째 직접 피해 18"), Index + 1), Result.DirectDamageResult.FinalDamage, 18);
			TestEqual(FString::Printf(TEXT("P51 TC17 %d번째 부위 HP"), Index + 1), Root.CurrentHP, 10000 - 18 * (Index + 1));
		}
		if (Battle.Runtime)
		{
			TestEqual(TEXT("P51 TC01 집중 발동 집계 1"), GetState(Battle).FocusBloomActivations, 1);
		}
	}

	// TC-03: 3타 1행동은 스택 +1
	{
		const FP51Battle Battle = StartBattle(TEXT("TC03"), Focus, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, Blunt3, RootId, Result, TEXT("TC03"))
			&& TestEqual(TEXT("P51 TC03 직접 타격 3개"), Result.DirectResults.Num(), 3))
		{
			TestEqual(TEXT("P51 TC03 스택 1"), GetState(Battle).FocusStack, 1);
			TestEqual(TEXT("P51 TC03 누적 54"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 54);
		}
	}

	// TC-19·08: 스택 2에서 3타 발동. 2타째에 손상(108 > 72)돼도 보상은 누적으로 고정, 3타째 분산은 기본 13.
	{
		const FP51Battle Battle = StartBattle(TEXT("TC19"), Focus, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC19 준비1"))
			&& Execute(Battle, BluntHit, RootId, Result, TEXT("TC19 준비2"))
			&& Execute(Battle, Blunt3, RootId, Result, TEXT("TC19 발동"))
			&& TestEqual(TEXT("P51 TC19 직접 타격 3개"), Result.DirectResults.Num(), 3))
		{
			int32 HitCount = 0;
			int32 BloomAppliedCount = 0;
			for (const FSkillDirectTargetResult& Direct : Result.DirectResults)
			{
				HitCount += Direct.Outcome == ESkillTargetOutcome::Hit ? 1 : 0;
				BloomAppliedCount += Direct.bGajiBloomApplied ? 1 : 0;
				TestEqual(TEXT("P51 TC17 발동 행동 직접 피해 18"), Direct.DirectDamageResult.FinalDamage, 18);
			}
			const FGajiCombatState State = GetState(Battle);
			TestEqual(TEXT("P51 TC19 명중 3"), HitCount, 3);
			TestEqual(TEXT("P51 TC19 보정 타격 표시 = 명중 수 3"), BloomAppliedCount, 3);
			TestEqual(TEXT("P51 TC19 발동 행동 표시 1개 (누적)"), Result.GajiBloom, EGajiBloomKind::FocusAccumulation);
			TestEqual(TEXT("P51 TC19 발동 집계 1"), State.FocusBloomActivations, 1);
			TestEqual(TEXT("P51 TC19 발동 뒤 스택 0"), State.FocusStack, 0);
			const FPartRuntime Root = GetPart(Battle, RootId);
			TestEqual(TEXT("P51 TC08 누적 36 + 36×3 = 144"), Accumulation(Root, EAttackType::Blunt), 144);
			TestEqual(TEXT("P51 TC08 행동 중 손상"), Root.State, EPartState::Damaged);
			if (TestEqual(TEXT("P51 TC08 분산 1건 (3타째)"), Result.SecondaryResults.Num(), 1))
			{
				TestEqual(TEXT("P51 TC08 분산 종류"), Result.SecondaryResults[0].DamageType, ESecondaryDamageType::DamagedDispersion);
				TestEqual(TEXT("P51 TC08 분산 증폭 없음 13"), Result.SecondaryResults[0].AllocatedDamage, 13);
				TestEqual(TEXT("P51 TC08 분산 적용 13"), Result.SecondaryResults[0].AppliedDamage, 13);
			}
		}
	}

	// TC-53-04: 스택 2에서 비필중 3타로 발동, 3타 중 2타 명중 → 꽃 알림 2회, 발동 집계 1, 스택 0.
	{
		USkillDefinition* Blunt3Roll = MakeSkill(TEXT("P53Blunt3Roll"), EAttackType::Blunt, false, 3, ESkillTargetMode::Single);
		bool bFound = false;
		for (int32 Seed = 1; Seed < 200 && !bFound; ++Seed)
		{
			const FP51Battle Battle = StartBattle(TEXT("TC53-04"), Focus, Target, Seed);
			FSkillExecutionResult Result;
			if (!Battle.Runtime || !Execute(Battle, BluntHit, RootId, Result, TEXT("TC53-04 준비1"))
				|| !Execute(Battle, BluntHit, RootId, Result, TEXT("TC53-04 준비2")))
			{
				break;
			}
			int32 BloomHitCount = 0;
			const FDelegateHandle Counter = Battle.Runtime->OnGajiBloomHit.AddLambda([&BloomHitCount](FGuid, FName, EGajiBloomKind)
			{
				++BloomHitCount;
			});
			const bool bExecuted = Execute(Battle, Blunt3Roll, RootId, Result, FString::Printf(TEXT("TC53-04 Seed %d 발동"), Seed));
			Battle.Runtime->OnGajiBloomHit.Remove(Counter);
			if (!bExecuted) break;
			const int32 HitCount = Algo::CountIf(Result.DirectResults, [](const FSkillDirectTargetResult& Direct)
			{
				return Direct.Outcome == ESkillTargetOutcome::Hit;
			});
			if (Result.DirectResults.Num() != 3 || HitCount != 2) continue;
			bFound = true;
			const FGajiCombatState State = GetState(Battle);
			TestEqual(TEXT("P53 TC04 3타 중 2타 명중 → 꽃 알림 2"), BloomHitCount, 2);
			TestEqual(TEXT("P53 TC04 발동 행동 표시 (누적)"), Result.GajiBloom, EGajiBloomKind::FocusAccumulation);
			TestEqual(TEXT("P53 TC04 발동 집계 1"), State.FocusBloomActivations, 1);
			TestEqual(TEXT("P53 TC04 발동 뒤 스택 0"), State.FocusStack, 0);
		}
		TestTrue(TEXT("P53 TC04 3타 중 2타 명중 Seed 찾기"), bFound);
	}

	// TC-09: 이미 손상된 부위 발동. 직접 20 → 분산 15 → ×2 = 30 → 받는 HP 20 상한. 누적 증폭 없음.
	{
		const FP51Battle Battle = StartBattle(TEXT("TC09"), Focus, Target20, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC09 준비1"))
			&& Execute(Battle, BluntHit, RootId, Result, TEXT("TC09 준비2"))
			&& TestTrue(TEXT("P51 TC09 부위 손상 준비"), Battle.Runtime->SetPartState(Battle.TargetId, RootId, EPartState::Damaged))
			&& TestTrue(TEXT("P51 TC09 받는 HP 20 준비"), Battle.Runtime->ChangePartHP(Battle.TargetId, ChildId, -9980))
			&& Execute(Battle, BluntHit, RootId, Result, TEXT("TC09 발동")))
		{
			TestEqual(TEXT("P51 TC09 발동은 분산"), Result.GajiBloom, EGajiBloomKind::FocusDispersion);
			TestEqual(TEXT("P51 TC09 직접 피해 20"), Result.DirectDamageResult.FinalDamage, 20);
			TestEqual(TEXT("P51 TC09 누적 증폭 없음 40 + 20"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 60);
			if (TestEqual(TEXT("P51 TC09 분산 1건"), Result.SecondaryResults.Num(), 1))
			{
				TestEqual(TEXT("P51 TC09 분산 몫 15×2 = 30"), Result.SecondaryResults[0].AllocatedDamage, 30);
				TestEqual(TEXT("P51 TC09 받는 HP 상한 20"), Result.SecondaryResults[0].AppliedDamage, 20);
			}
			TestEqual(TEXT("P51 TC09 받는 부위 HP 0"), GetPart(Battle, ChildId).CurrentHP, 0);
		}
	}

	// 분산 순서: 받는 부위 2개, Pool 15 → 8·7 → 발동 16·14 (×2 뒤 나누기라면 15·15)
	{
		const FP51Battle Battle = StartBattle(TEXT("분산 순서"), Focus, TargetTwo, 51);
		if (Battle.Runtime && TestTrue(TEXT("P51 분산 순서 손상 준비"),
			Battle.Runtime->SetPartState(Battle.TargetId, RootId, EPartState::Damaged)))
		{
			const int32 ExpectedChild[3] = {8, 8, 16};
			const int32 ExpectedChild2[3] = {7, 7, 14};
			for (int32 Index = 0; Index < 3; ++Index)
			{
				FSkillExecutionResult Result;
				if (!Execute(Battle, BluntHit, RootId, Result, FString::Printf(TEXT("분산 순서 %d번째"), Index + 1)))
				{
					break;
				}
				const FSecondaryDamageResult* Child = FindSecondary(Result, ChildId);
				const FSecondaryDamageResult* Child2 = FindSecondary(Result, Child2Id);
				if (TestNotNull(TEXT("P51 분산 순서 Child 몫"), Child) && TestNotNull(TEXT("P51 분산 순서 Child2 몫"), Child2))
				{
					TestEqual(FString::Printf(TEXT("P51 분산 순서 %d번째 Child"), Index + 1), Child->AppliedDamage, ExpectedChild[Index]);
					TestEqual(FString::Printf(TEXT("P51 분산 순서 %d번째 Child2"), Index + 1), Child2->AppliedDamage, ExpectedChild2[Index]);
				}
			}
			TestEqual(TEXT("P51 분산 순서 누적 증폭 없음 60"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 60);
		}
	}

	// TC-05: 스택 2 → 방어 → 다음 라운드 같은 부위 명중은 발동
	{
		FP51Battle Battle = StartBattle(TEXT("TC05"), Focus, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC05 준비1"))
			&& Execute(Battle, BluntHit, RootId, Result, TEXT("TC05 준비2"))
			&& PassTurn(Battle, EBattleActionType::Guard, TEXT("TC05 방어")))
		{
			const FGajiCombatState State = GetState(Battle);
			TestEqual(TEXT("P51 TC05 방어·차례 경계 뒤 스택 2 유지"), State.FocusStack, 2);
			TestTrue(TEXT("P51 TC05 방어·차례 경계 뒤 열매 조건 유지"), State.bFocusFruitReady);
			if (Execute(Battle, BluntHit, RootId, Result, TEXT("TC05 발동")))
			{
				TestEqual(TEXT("P51 TC05 발동"), Result.GajiBloom, EGajiBloomKind::FocusAccumulation);
				TestEqual(TEXT("P51 TC05 누적 36 + 36"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 72);
			}
		}
	}

	// TC-15: 전환 A → 대기·차례 경계 → A는 미적용 → B는 적용
	{
		FP51Battle Battle = StartBattle(TEXT("TC15"), Switch, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC15 A"))
			&& PassTurn(Battle, EBattleActionType::Wait, TEXT("TC15 대기")))
		{
			TestEqual(TEXT("P51 TC15 대기 뒤 직전 표적 A 유지"), GetState(Battle).LastPartId, RootId);
			if (Execute(Battle, BluntHit, RootId, Result, TEXT("TC15 다시 A")))
			{
				TestEqual(TEXT("P51 TC15 A→A 꽃 없음"), Result.GajiBloom, EGajiBloomKind::None);
				TestEqual(TEXT("P51 TC15 A 누적 25 + 18"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 43);
			}
			if (Execute(Battle, BluntHit, ChildId, Result, TEXT("TC15 B")))
			{
				TestEqual(TEXT("P51 TC15 A→B 전환 꽃"), Result.GajiBloom, EGajiBloomKind::Switch);
				TestEqual(TEXT("P51 TC15 B 누적 25"), Accumulation(GetPart(Battle, ChildId), EAttackType::Blunt), 25);
				TestEqual(TEXT("P51 TC15 전환 집계 2"), GetState(Battle).SwitchBloomActivations, 2);
			}
		}
	}

	// TC-07: 이번 공격으로 집중 부위 절단 → 스택 0·대상 없음·열매 해제, 전환 기억 유지
	{
		const FP51Battle Battle = StartBattle(TEXT("TC07 절단"), Focus, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, SlashHit, RootId, Result, TEXT("TC07 절단 준비"))
			&& TestEqual(TEXT("P51 TC07 절단 전 스택 1"), GetState(Battle).FocusStack, 1)
			&& Execute(Battle, SlashHit, RootId, Result, TEXT("TC07 절단")))
		{
			const FGajiCombatState State = GetState(Battle);
			TestEqual(TEXT("P51 TC07 절단됨 (참격 36 > 20)"), GetPart(Battle, RootId).State, EPartState::Severed);
			TestFalse(TEXT("P51 TC07 절단 뒤 집중 대상 없음"), State.FocusUnitId.IsValid());
			TestEqual(TEXT("P51 TC07 절단 뒤 집중 부위 없음"), State.FocusPartId, FName(NAME_None));
			TestEqual(TEXT("P51 TC07 절단 뒤 스택 0"), State.FocusStack, 0);
			TestFalse(TEXT("P51 TC07 절단 뒤 열매 해제"), State.bFocusFruitReady);
			TestEqual(TEXT("P51 TC07 절단 뒤 직전 표적 적 유지"), State.LastUnitId, Battle.TargetId);
			TestEqual(TEXT("P51 TC07 절단 뒤 직전 표적 부위 유지"), State.LastPartId, RootId);
		}
	}
	{
		const FP51Battle Battle = StartBattle(TEXT("TC07 사망"), Focus, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC07 사망 준비"))
			&& TestTrue(TEXT("P51 TC07 사망 처리"), Battle.Runtime->ChangeTotalHP(Battle.TargetId, -100000)))
		{
			const FGajiCombatState State = GetState(Battle);
			TestTrue(TEXT("P51 TC07 대상 사망"), Battle.Runtime->IsUnitDead(Battle.TargetId));
			TestFalse(TEXT("P51 TC07 사망 뒤 집중 대상 없음"), State.FocusUnitId.IsValid());
			TestEqual(TEXT("P51 TC07 사망 뒤 스택 0"), State.FocusStack, 0);
			TestFalse(TEXT("P51 TC07 사망 뒤 열매 해제"), State.bFocusFruitReady);
			TestEqual(TEXT("P51 TC07 사망 뒤 직전 표적 유지"), State.LastPartId, RootId);
		}
	}

	// TC-16: 전환 A 공격 → A 절단 → 다음 공격(B)은 ×1.4
	{
		const FP51Battle Battle = StartBattle(TEXT("TC16"), Switch, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC16 A"))
			&& TestTrue(TEXT("P51 TC16 A 절단"), Battle.Runtime->SetPartState(Battle.TargetId, RootId, EPartState::Severed))
			&& Execute(Battle, BluntHit, ChildId, Result, TEXT("TC16 다음 공격")))
		{
			TestEqual(TEXT("P51 TC16 절단 뒤 전환 꽃"), Result.GajiBloom, EGajiBloomKind::Switch);
			TestEqual(TEXT("P51 TC16 절단 뒤 누적 25"), Accumulation(GetPart(Battle, ChildId), EAttackType::Blunt), 25);
		}
	}

	// TC-10: 집중 열매. 첫 행동 68.5(+0) → 필중 명중 → 다음 행동 73.5(+5). 비필중·고정 Seed.
	{
		const FP51Battle Battle = StartBattle(TEXT("TC10"), Focus, Target, 51);
		FSkillExecutionResult First;
		FSkillExecutionResult Hit;
		FSkillExecutionResult Next;
		if (Battle.Runtime && Execute(Battle, BluntRoll, RootId, First, TEXT("TC10 첫 행동"))
			&& Execute(Battle, BluntHit, RootId, Hit, TEXT("TC10 필중 명중"))
			&& Execute(Battle, BluntRoll, RootId, Next, TEXT("TC10 다음 행동")))
		{
			TestEqual(TEXT("P51 TC10 첫 행동 적중률 68.5"), First.HitCheckResult.HitChance, 68.5f);
			TestEqual(TEXT("P51 TC10 첫 행동 적중 여부는 Roll ≤ 685"), First.HitCheckResult.bHit, First.HitCheckResult.Roll <= 685);
			TestEqual(TEXT("P51 TC10 다음 행동 적중률 73.5"), Next.HitCheckResult.HitChance, 73.5f);
			TestEqual(TEXT("P51 TC10 다음 행동 적중 여부는 Roll ≤ 735"), Next.HitCheckResult.bHit, Next.HitCheckResult.Roll <= 735);
		}
	}

	// TC-11: 전환 꽃, 전투 첫 공격. 적중률 73.5(비필중) / 누적 18×1.4 = 25(필중)
	{
		const FP51Battle Battle = StartBattle(TEXT("TC11 적중률"), Switch, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntRoll, RootId, Result, TEXT("TC11 적중률")))
		{
			TestEqual(TEXT("P51 TC11 첫 공격 적중률 73.5"), Result.HitCheckResult.HitChance, 73.5f);
			TestEqual(TEXT("P51 TC11 적중 여부는 Roll ≤ 735"), Result.HitCheckResult.bHit, Result.HitCheckResult.Roll <= 735);
		}
	}
	{
		const FP51Battle Battle = StartBattle(TEXT("TC11 누적"), Switch, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC11 누적")))
		{
			TestEqual(TEXT("P51 TC11 누적 25"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 25);
			TestEqual(TEXT("P51 TC11 직접 피해 18 유지"), Result.DirectDamageResult.FinalDamage, 18);
			TestEqual(TEXT("P51 TC11 부위 HP 감소 18"), GetPart(Battle, RootId).CurrentHP, 10000 - 18);
			TestEqual(TEXT("P51 TC11 전환 꽃"), Result.GajiBloom, EGajiBloomKind::Switch);
			TestTrue(TEXT("P51 TC11 보정 타격 표시"), Result.DirectResults[0].bGajiBloomApplied);
			TestEqual(TEXT("P51 TC11 전환 집계 1"), GetState(Battle).SwitchBloomActivations, 1);
		}
	}

	// 참격 행동은 꽃 누적 배율 없음(타격 한정). 발동 표시·집계는 한다.
	{
		const FP51Battle Battle = StartBattle(TEXT("참격"), Switch, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, SlashHit, RootId, Result, TEXT("참격")))
		{
			TestEqual(TEXT("P51 참격 누적 18 (×1.4 없음)"), Accumulation(GetPart(Battle, RootId), EAttackType::Slash), 18);
			TestEqual(TEXT("P51 참격 행동도 전환 꽃 표시"), Result.GajiBloom, EGajiBloomKind::Switch);
			TestTrue(TEXT("P51 참격 보정 타격 표시"), Result.DirectResults[0].bGajiBloomApplied);
			TestEqual(TEXT("P51 참격 전환 집계 1"), GetState(Battle).SwitchBloomActivations, 1);
		}
	}

	// TC-18: 전체 공격, 주 부위 Root만 보정. 적중률 73.5 / 68.5(비필중), 누적 25 / 18(필중)
	{
		const FP51Battle Battle = StartBattle(TEXT("TC18 적중률"), Switch, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, AllRoll, RootId, Result, TEXT("TC18 적중률")))
		{
			const FSkillDirectTargetResult* Root = FindDirect(Result, RootId);
			const FSkillDirectTargetResult* Child = FindDirect(Result, ChildId);
			if (TestNotNull(TEXT("P51 TC18 주 부위 타격"), Root) && TestNotNull(TEXT("P51 TC18 비주 부위 타격"), Child))
			{
				TestEqual(TEXT("P51 TC18 주 부위 적중률 73.5"), Root->HitCheckResult.HitChance, 73.5f);
				TestEqual(TEXT("P51 TC18 비주 부위 적중률 68.5"), Child->HitCheckResult.HitChance, 68.5f);
			}
		}
	}
	{
		const FP51Battle Battle = StartBattle(TEXT("TC18 누적"), Switch, Target, 51);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, AllHit, RootId, Result, TEXT("TC18 누적")))
		{
			const FSkillDirectTargetResult* Root = FindDirect(Result, RootId);
			const FSkillDirectTargetResult* Child = FindDirect(Result, ChildId);
			if (TestNotNull(TEXT("P51 TC18 주 부위 타격"), Root) && TestNotNull(TEXT("P51 TC18 비주 부위 타격"), Child))
			{
				TestTrue(TEXT("P51 TC18 주 부위 보정 표시"), Root->bGajiBloomApplied);
				TestFalse(TEXT("P51 TC18 비주 부위 보정 표시 없음"), Child->bGajiBloomApplied);
			}
			TestEqual(TEXT("P51 TC18 주 부위 누적 25"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 25);
			TestEqual(TEXT("P51 TC18 비주 부위 누적 18"), Accumulation(GetPart(Battle, ChildId), EAttackType::Blunt), 18);
		}
	}

	// TC-04 실행: 집중 스택 1에서 같은 부위 비필중 공격이 빗나감 → 스택·열매 유지
	{
		// 라운드 순서 Roll 2회 → 필중 명중 Roll → 골절 Roll → 이번 명중 Roll(> 735)
		const int32 Seed = FindSeed([](FRandomStream& Stream)
		{
			Stream.RandRange(1, 8);
			Stream.RandRange(1, 8);
			Stream.RandRange(1, 1000);
			Stream.FRand();
			return Stream.RandRange(1, 1000) > 735;
		});
		const FP51Battle Battle = TestNotEqual(TEXT("P51 TC04 빗나감 Seed 찾기"), Seed, int32(INDEX_NONE))
			? StartBattle(TEXT("TC04 빗나감"), Focus, Target, Seed) : FP51Battle();
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntHit, RootId, Result, TEXT("TC04 준비"))
			&& Execute(Battle, BluntRoll, RootId, Result, TEXT("TC04 빗나감")))
		{
			const FGajiCombatState State = GetState(Battle);
			TestEqual(TEXT("P51 TC04 빗나감 결과"), Result.DirectResults[0].Outcome, ESkillTargetOutcome::Miss);
			TestEqual(TEXT("P51 TC04 열매 적용 적중률 73.5"), Result.HitCheckResult.HitChance, 73.5f);
			TestEqual(TEXT("P51 TC04 빗나감 꽃 없음"), Result.GajiBloom, EGajiBloomKind::None);
			TestEqual(TEXT("P51 TC04 빗나감 스택 1 유지"), State.FocusStack, 1);
			TestTrue(TEXT("P51 TC04 빗나감 열매 조건 유지"), State.bFocusFruitReady);
		}
	}

	// TC-14 실행: 전환 첫 공격 B가 빗나감 → 집계 없음 → 다시 B는 전환 아님
	{
		const int32 Seed = FindSeed([](FRandomStream& Stream)
		{
			Stream.RandRange(1, 8);
			Stream.RandRange(1, 8);
			return Stream.RandRange(1, 1000) > 735;
		});
		const FP51Battle Battle = TestNotEqual(TEXT("P51 TC14 빗나감 Seed 찾기"), Seed, int32(INDEX_NONE))
			? StartBattle(TEXT("TC14 빗나감"), Switch, Target, Seed) : FP51Battle();
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, BluntRoll, RootId, Result, TEXT("TC14 빗나감")))
		{
			TestEqual(TEXT("P51 TC14 빗나감 결과"), Result.DirectResults[0].Outcome, ESkillTargetOutcome::Miss);
			TestEqual(TEXT("P51 TC14 빗나감 꽃 없음"), Result.GajiBloom, EGajiBloomKind::None);
			TestFalse(TEXT("P51 TC14 빗나감 보정 타격 표시 없음"), Result.DirectResults[0].bGajiBloomApplied);
			TestEqual(TEXT("P51 TC14 빗나감 집계 0"), GetState(Battle).SwitchBloomActivations, 0);
			TestEqual(TEXT("P51 TC14 빗나가도 직전 표적 B"), GetState(Battle).LastPartId, RootId);
			if (Execute(Battle, BluntHit, RootId, Result, TEXT("TC14 다시 B")))
			{
				TestEqual(TEXT("P51 TC14 B→B 꽃 없음"), Result.GajiBloom, EGajiBloomKind::None);
				TestEqual(TEXT("P51 TC14 B→B 누적 18"), Accumulation(GetPart(Battle, RootId), EAttackType::Blunt), 18);
			}
		}
	}

	// TC-20: 새 전투 시작은 초기 상태, 입력 효과는 그대로 복사
	{
		const FP51Battle Battle = StartBattle(TEXT("TC20"), Focus, Target, 51);
		if (Battle.Runtime)
		{
			FBattleUnitRuntime Unit;
			Battle.Runtime->GetUnitRuntime(Battle.AttackerId, Unit);
			const FGajiCombatState& State = Unit.GajiState;
			TestFalse(TEXT("P51 TC20 집중 대상 없음"), State.FocusUnitId.IsValid());
			TestEqual(TEXT("P51 TC20 집중 부위 없음"), State.FocusPartId, FName(NAME_None));
			TestEqual(TEXT("P51 TC20 스택 0"), State.FocusStack, 0);
			TestFalse(TEXT("P51 TC20 열매 조건 없음"), State.bFocusFruitReady);
			TestFalse(TEXT("P51 TC20 직전 표적 없음"), State.LastUnitId.IsValid());
			TestEqual(TEXT("P51 TC20 직전 부위 없음"), State.LastPartId, FName(NAME_None));
			TestEqual(TEXT("P51 TC20 집중 집계 0"), State.FocusBloomActivations, 0);
			TestEqual(TEXT("P51 TC20 전환 집계 0"), State.SwitchBloomActivations, 0);
			TestEqual(TEXT("P51 입력 복사 열매 5"), Unit.GajiEffects.FocusAccuracyBonus, 5);
			TestEqual(TEXT("P51 입력 복사 꽃 200"), Unit.GajiEffects.FocusBloomPercent, 200);
			TestEqual(TEXT("P51 입력 복사 발동 3"), Unit.GajiEffects.FocusBloomTriggerCount, 3);
			FBattleUnitRuntime TargetUnit;
			Battle.Runtime->GetUnitRuntime(Battle.TargetId, TargetUnit);
			TestEqual(TEXT("P51 다른 유닛 효과 없음"), TargetUnit.GajiEffects.FocusBloomPercent, 0);
		}
	}

	// StartBattle 입력 거절: 음수, 배율 1~99, 꽃 켜짐+발동 0, 집중·전환 동시
	{
		TArray<FGajiCombatEffects> BadEffects;
		BadEffects.AddDefaulted_GetRef().FocusAccuracyBonus = -1;
		BadEffects.AddDefaulted_GetRef().SwitchBloomPercent = -140;
		FGajiCombatEffects& LowPercent = BadEffects.Add_GetRef(Focus);
		LowPercent.FocusBloomPercent = 50;
		FGajiCombatEffects& NoTrigger = BadEffects.Add_GetRef(Focus);
		NoTrigger.FocusBloomTriggerCount = 0;
		FGajiCombatEffects& Both = BadEffects.Add_GetRef(Focus);
		Both.SwitchAccuracyBonus = 5;
		for (int32 Index = 0; Index < BadEffects.Num() * 2; ++Index)
		{
			const bool bAllySide = Index >= BadEffects.Num();
			UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
			UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Runtime);
			FBattleParticipantInput AllyInput;
			AllyInput.Definition = Target;
			AllyInput.PartyEquipmentState = Party;
			AllyInput.CharacterId = FGuid::NewGuid();
			FBattleParticipantInput EnemyInput;
			EnemyInput.Definition = Attacker;
			(bAllySide ? AllyInput : EnemyInput).GajiEffects = BadEffects[Index % BadEffects.Num()];
			if (TestTrue(TEXT("P51 거절 준비 등록"), Party->RegisterCharacter(AllyInput.CharacterId, Target)))
			{
				TestFalse(FString::Printf(TEXT("P51 잘못된 가지 입력 %d (%s) 거절"), Index % BadEffects.Num(),
					bAllySide ? TEXT("아군") : TEXT("적")), Runtime->StartBattle({AllyInput}, {EnemyInput}, 51));
				TestEqual(TEXT("P51 거절 뒤 전투 시작 전"), Runtime->GetBattlePhase(), EBattlePhase::NotStarted);
			}
		}
	}

	// 효과 없음 회귀: P50 값 그대로(적중률 68.5, 첫 Roll은 기대 난수열 첫 값, 누적 18, 표시 없음)
	{
		const FP51Battle Battle = StartBattle(TEXT("효과 없음"), FGajiCombatEffects(), Target, 51);
		FSkillExecutionResult Roll;
		FSkillExecutionResult Hit;
		if (Battle.Runtime && Execute(Battle, BluntRoll, RootId, Roll, TEXT("효과 없음 비필중"))
			&& Execute(Battle, BluntHit, ChildId, Hit, TEXT("효과 없음 필중")))
		{
			FRandomStream Expected(51);
			Expected.RandRange(1, 8);
			Expected.RandRange(1, 8);
			TestEqual(TEXT("P51 효과 없음 적중률 68.5"), Roll.HitCheckResult.HitChance, 68.5f);
			TestEqual(TEXT("P51 효과 없음 Roll은 기대 난수열 첫 값"), Roll.HitCheckResult.Roll, Expected.RandRange(1, 1000));
			TestEqual(TEXT("P51 효과 없음 누적 18"), Accumulation(GetPart(Battle, ChildId), EAttackType::Blunt), 18);
			TestEqual(TEXT("P51 효과 없음 꽃 없음"), Hit.GajiBloom, EGajiBloomKind::None);
			TestFalse(TEXT("P51 효과 없음 보정 타격 표시 없음"), Hit.DirectResults[0].bGajiBloomApplied);
			TestEqual(TEXT("P51 효과 없음 스택 0"), GetState(Battle).FocusStack, 0);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGajiWearerApplyTest, "ProjectTAL.P67.GajiWearerApply",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGajiWearerApplyTest::RunTest(const FString& Parameters)
{
	// P51 틀: 공격자 명중 82·속도 100. 대상은 방어 10·회피 8·속도 11 → 피해 20은 직접 18, 적중률 68.5.
	const FName RootId(TEXT("Root"));
	const FName ChildId(TEXT("Child"));
	const FName HandId(TEXT("HandA"));
	const auto MakeUnit = [](const float Speed, const float Defense, const TArray<FName>& PartIds)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = 100000;
		Unit->Speed = Speed;
		Unit->Accuracy = 82.0f;
		Unit->EvasionRate = 8.0f;
		Unit->Defense = Defense;
		Unit->bUsesActionPoints = true;
		Unit->MaxActionPoints = 50;
		Unit->InitialActionPoints = 50;
		for (const FName PartId : PartIds)
		{
			FPartDefinition Part;
			Part.PartId = PartId;
			Part.DisplayName = FText::FromName(PartId);
			Part.MaxHP = 10000;
			for (const FName OtherId : PartIds)
			{
				if (OtherId != PartId && (PartId == PartIds[0] || OtherId == PartIds[0]))
				{
					Part.ConnectedPartIds.Add(OtherId);
				}
			}
			Part.AttackTypes.FindChecked(EAttackType::Blunt).bCanDestroy = true;
			Part.AttackTypes.FindChecked(EAttackType::Blunt).DestructionResistance = 72;
			Unit->Parts.Add(Part);
		}
		Unit->InitialTargetPartId = PartIds[0];
		return Unit;
	};
	UUnitDefinition* Attacker = MakeUnit(100.0f, 0.0f, {HandId});
	UUnitDefinition* Target = MakeUnit(11.0f, 10.0f, {RootId, ChildId});
	const auto MakeSkill = [&](const TCHAR* SkillId, const bool bAlwaysHits)
	{
		USkillDefinition* Skill = NewObject<USkillDefinition>();
		Skill->SkillId = SkillId;
		Skill->DisplayName = FText::FromString(SkillId);
		Skill->AttackType = EAttackType::Blunt;
		Skill->BaseDamage = 20.0f;
		Skill->ActionPointCost = 1;
		Skill->bAlwaysHits = bAlwaysHits;
		Skill->UsageParts.PartIds = {HandId};
		return Skill;
	};
	USkillDefinition* BluntHit = MakeSkill(TEXT("P67BluntHit"), true);
	USkillDefinition* BluntRoll = MakeSkill(TEXT("P67BluntRoll"), false);

	const auto EffectsText = [](const FGajiCombatEffects& Effects)
	{
		return FString::Printf(TEXT("방어%d 속도%d 집중명중%d 집중꽃%d/%d 전환명중%d 전환꽃%d"),
			Effects.FocusDefenseBonus, Effects.SwitchSpeedBonus, Effects.FocusAccuracyBonus,
			Effects.FocusBloomPercent, Effects.FocusBloomTriggerCount, Effects.SwitchAccuracyBonus,
			Effects.SwitchBloomPercent);
	};
	const FString NoEffects = EffectsText(FGajiCombatEffects());
	FGajiCombatEffects Leaf;
	Leaf.FocusDefenseBonus = 5;
	FGajiCombatEffects Fruit = Leaf;
	Fruit.FocusAccuracyBonus = 5;
	FGajiCombatEffects Flower = Fruit;
	Flower.FocusBloomPercent = 200;
	Flower.FocusBloomTriggerCount = 3;
	FGajiCombatEffects SpeedLeaf;
	SpeedLeaf.SwitchSpeedBonus = 1;

	// P18 EquipTestWeapon 방식: 아군 공격자는 무기가 있어야 스킬을 쓴다.
	const auto EquipTestWeapon = [](UPartyEquipmentState* PartyState, const FGuid CharacterId, UUnitDefinition* Unit)
	{
		const FName ClassId(TEXT("P67TestWeapon"));
		Unit->AllowedWeaponClassIds.AddUnique(ClassId);
		UEquipmentDefinition* Weapon = NewObject<UEquipmentDefinition>(PartyState);
		Weapon->EquipmentId = TEXT("P67TestWeapon");
		Weapon->DisplayName = FText::FromString(TEXT("P67 Test Weapon"));
		Weapon->WeaponData.WeaponClassId = ClassId;
		Weapon->WeaponData.DamageMultiplier = 1.0f;
		Weapon->WeaponData.AccuracyModifier = 0.0f;
		Weapon->WeaponData.OperationProfile.PrimaryPartIds = {Unit->Parts[0].PartId};
		FEquipmentInstance Instance;
		return PartyState->CreateAndAddEquipment(Weapon, Instance)
			&& PartyState->TryEquip(CharacterId, EEquipmentSlot::MainHand, Instance.EquipmentInstanceId).bSuccess;
	};
	struct FP67Unit
	{
		UUnitDefinition* Definition = nullptr;
		FGajiCombatEffects Effects;
	};
	struct FP67Battle
	{
		UBattleRuntime* Runtime = nullptr;
		TArray<FGuid> AllyIds;
		FGuid EnemyId;
		FGuid ActiveId;
		int32 Round = 0;
	};
	const auto Start = [&](const FString& Label, const TArray<FP67Unit>& AllySpecs, const FP67Unit& EnemySpec,
		const int32 Seed, const bool bAllyWeapon)
	{
		FP67Battle Battle;
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Runtime);
		TArray<FBattleParticipantInput> AllyInputs;
		for (const FP67Unit& Spec : AllySpecs)
		{
			FBattleParticipantInput& Input = AllyInputs.AddDefaulted_GetRef();
			Input.Definition = Spec.Definition;
			Input.PartyEquipmentState = Party;
			Input.CharacterId = FGuid::NewGuid();
			Input.GajiEffects = Spec.Effects;
			if (!Party->RegisterCharacter(Input.CharacterId, Spec.Definition)
				|| (bAllyWeapon && !EquipTestWeapon(Party, Input.CharacterId, Spec.Definition)))
			{
				AddError(FString::Printf(TEXT("P67 %s: 아군 준비 실패"), *Label));
				return Battle;
			}
		}
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = EnemySpec.Definition;
		EnemyInput.GajiEffects = EnemySpec.Effects;
		if (!Runtime->StartBattle(AllyInputs, {EnemyInput}, Seed)
			|| !Runtime->BeginCurrentActivation(Battle.ActiveId, Battle.Round))
		{
			AddError(FString::Printf(TEXT("P67 %s: 전투 시작 실패"), *Label));
			return Battle;
		}
		for (const FBattleUnitRuntime& Unit : Runtime->GetAllies())
		{
			Battle.AllyIds.Add(Unit.UnitInstanceId);
		}
		Battle.EnemyId = Runtime->GetEnemies()[0].UnitInstanceId;
		Battle.Runtime = Runtime;
		return Battle;
	};
	const auto Execute = [&](const FP67Battle& Battle, const FGuid& ActorId, const FGuid& TargetId,
		USkillDefinition* Skill, FSkillExecutionResult& OutResult, const FString& Label)
	{
		FSkillExecutionRequest Request;
		Request.Skill = Skill;
		Request.UnitInstanceId = ActorId;
		Request.ExpectedRoundNumber = Battle.Round;
		Request.TargetUnitInstanceId = TargetId;
		Request.TargetPartId = RootId;
		return TestTrue(FString::Printf(TEXT("P67 %s 실행"), *Label), Battle.Runtime->ExecuteSkill(Request, OutResult));
	};
	const auto UnitEffects = [&](const FP67Battle& Battle, const FGuid& UnitId)
	{
		FBattleUnitRuntime Unit;
		Battle.Runtime->GetUnitRuntime(UnitId, Unit);
		return EffectsText(Unit.GajiEffects);
	};
	const auto FindEntry = [](const FBattleRoundState& View, const FGuid& UnitId)
	{
		return View.OrderedEntries.FindByPredicate([&UnitId](const FRoundOrderEntry& Entry)
		{
			return Entry.UnitInstanceId == UnitId;
		});
	};
	const auto FindSeed = [](TFunctionRef<bool(FRandomStream&)> Predicate)
	{
		for (int32 Seed = 0; Seed < 100000; ++Seed)
		{
			FRandomStream Stream(Seed);
			if (Predicate(Stream))
			{
				return Seed;
			}
		}
		return int32(INDEX_NONE);
	};

	// TC-01: 착용자 방어 10+5 → 직접 피해 17(20×100/115). 효과 없는 둘째 아군은 18, 적은 효과 0.
	{
		const FP67Battle Battle = Start(TEXT("TC01"), {{Target, Leaf}, {Target, FGajiCombatEffects()}},
			{Attacker, FGajiCombatEffects()}, 51, false);
		FSkillExecutionResult Wearer;
		FSkillExecutionResult Other;
		if (Battle.Runtime && Execute(Battle, Battle.EnemyId, Battle.AllyIds[0], BluntHit, Wearer, TEXT("TC01 착용자"))
			&& Execute(Battle, Battle.EnemyId, Battle.AllyIds[1], BluntHit, Other, TEXT("TC01 다른 아군")))
		{
			TestEqual(TEXT("P67 TC01 착용자 직접 피해 17"), Wearer.DirectDamageResult.FinalDamage, 17);
			TestEqual(TEXT("P67 TC01 다른 아군 직접 피해 18"), Other.DirectDamageResult.FinalDamage, 18);
			TestEqual(TEXT("P67 TC01 착용자 효과 = 입력"), UnitEffects(Battle, Battle.AllyIds[0]), EffectsText(Leaf));
			TestEqual(TEXT("P67 TC01 다른 아군 효과 없음"), UnitEffects(Battle, Battle.AllyIds[1]), NoEffects);
			TestEqual(TEXT("P67 TC01 적 효과 없음"), UnitEffects(Battle, Battle.EnemyId), NoEffects);
		}
	}

	// TC-02: 대상 속도 11+1 → 회피 +0.5 → 적중률 68.0(효과 없음 68.5). 라운드 기본 속도 12.
	for (const bool bLeaf : {false, true})
	{
		const FString Label = bLeaf ? TEXT("TC02 전환 잎") : TEXT("TC02 효과 없음");
		const FP67Battle Battle = Start(Label, {{Target, bLeaf ? SpeedLeaf : FGajiCombatEffects()}},
			{Attacker, FGajiCombatEffects()}, 50, false);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, Battle.EnemyId, Battle.AllyIds[0], BluntRoll, Result, Label))
		{
			TestEqual(FString::Printf(TEXT("P67 %s 적중률"), *Label), Result.HitCheckResult.HitChance, bLeaf ? 68.0f : 68.5f);
			FBattleRoundState View;
			FGuid CurrentId;
			const FRoundOrderEntry* Entry = Battle.Runtime->GetCurrentRoundView(View, CurrentId)
				? FindEntry(View, Battle.AllyIds[0]) : nullptr;
			if (TestNotNull(FString::Printf(TEXT("P67 %s 라운드 항목"), *Label), Entry))
			{
				TestEqual(FString::Printf(TEXT("P67 %s 기본 속도"), *Label), Entry->BaseSpeed, bLeaf ? 12.0f : 11.0f);
				TestEqual(FString::Printf(TEXT("P67 %s 최종 속도 = 기본 + Roll"), *Label), Entry->FinalSpeed,
					Entry->BaseSpeed + Entry->RandomRoll);
			}
		}
	}

	// TC-02 행동 순서: 속도 11·Roll이 같은 아군·적은 아군 먼저. 적에게만 속도 +1이면 적 먼저.
	{
		const int32 TieSeed = FindSeed([](FRandomStream& Stream)
		{
			return Stream.RandRange(1, 8) == Stream.RandRange(1, 8);
		});
		for (const bool bEnemyLeaf : {false, true})
		{
			const FString Label = bEnemyLeaf ? TEXT("TC02 순서 적 속도+1") : TEXT("TC02 순서 동률");
			const FP67Battle Battle = TestNotEqual(TEXT("P67 TC02 동률 Seed 찾기"), TieSeed, int32(INDEX_NONE))
				? Start(Label, {{Target, FGajiCombatEffects()}}, {Target, bEnemyLeaf ? SpeedLeaf : FGajiCombatEffects()},
					TieSeed, false)
				: FP67Battle();
			if (Battle.Runtime)
			{
				TestEqual(FString::Printf(TEXT("P67 %s 먼저 행동"), *Label), Battle.ActiveId,
					bEnemyLeaf ? Battle.EnemyId : Battle.AllyIds[0]);
				FBattleRoundState View;
				FGuid CurrentId;
				const FRoundOrderEntry* Ally = Battle.Runtime->GetCurrentRoundView(View, CurrentId)
					? FindEntry(View, Battle.AllyIds[0]) : nullptr;
				const FRoundOrderEntry* Enemy = FindEntry(View, Battle.EnemyId);
				if (TestNotNull(TEXT("P67 TC02 아군 항목"), Ally) && TestNotNull(TEXT("P67 TC02 적 항목"), Enemy))
				{
					TestEqual(FString::Printf(TEXT("P67 %s 같은 Roll"), *Label), Ally->RandomRoll, Enemy->RandomRoll);
					TestEqual(FString::Printf(TEXT("P67 %s 적 기본 속도"), *Label), Enemy->BaseSpeed, bEnemyLeaf ? 12.0f : 11.0f);
				}
			}
		}
	}

	// TC-04: 같은 정의·같은 입력으로 새 Runtime 3번 → 매번 17
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FString Label = FString::Printf(TEXT("TC04 %d회"), Index + 1);
		const FP67Battle Battle = Start(Label, {{Target, Leaf}}, {Attacker, FGajiCombatEffects()}, 51, false);
		FSkillExecutionResult Result;
		if (Battle.Runtime && Execute(Battle, Battle.EnemyId, Battle.AllyIds[0], BluntHit, Result, Label))
		{
			TestEqual(FString::Printf(TEXT("P67 %s 직접 피해 17"), *Label), Result.DirectDamageResult.FinalDamage, 17);
			TestEqual(FString::Printf(TEXT("P67 %s 효과 = 입력"), *Label), UnitEffects(Battle, Battle.AllyIds[0]), EffectsText(Leaf));
		}
	}

	// TC-05~07: 착용자가 같은 부위를 필중 → 비필중 → 필중 3회. 비필중 Roll은 명중하는 Seed.
	{
		// 라운드 Roll 2회 → 필중 Roll → 골절 Roll → 비필중 Roll(≤ 685)
		const int32 HitSeed = FindSeed([](FRandomStream& Stream)
		{
			Stream.RandRange(1, 8);
			Stream.RandRange(1, 8);
			Stream.RandRange(1, 1000);
			Stream.FRand();
			return Stream.RandRange(1, 1000) <= 685;
		});
		struct FStageCase
		{
			const TCHAR* Label;
			FGajiCombatEffects Effects;
			float HitChance;
			int32 Accumulation[5];
			int32 BloomIndex;
		};
		const FStageCase Cases[] = {
			{TEXT("TC05 잎만"), Leaf, 68.5f, {18, 36, 54, 72, 90}, INDEX_NONE},
			{TEXT("TC06 잎·열매"), Fruit, 73.5f, {18, 36, 54, 72, 90}, INDEX_NONE},
			{TEXT("TC07 잎·열매·꽃"), Flower, 73.5f, {18, 36, 72, 90, 108}, 2},
		};
		USkillDefinition* const Sequence[5] = {BluntHit, BluntRoll, BluntHit, BluntHit, BluntHit};
		for (const FStageCase& Case : Cases)
		{
			const FP67Battle Battle = TestNotEqual(TEXT("P67 명중 Seed 찾기"), HitSeed, int32(INDEX_NONE))
				? Start(Case.Label, {{Target, FGajiCombatEffects()}}, {Attacker, Case.Effects}, HitSeed, false)
				: FP67Battle();
			for (int32 Index = 0; Battle.Runtime && Index < 5; ++Index)
			{
				const FString Label = FString::Printf(TEXT("%s %d번째"), Case.Label, Index + 1);
				FSkillExecutionResult Result;
				if (!Execute(Battle, Battle.EnemyId, Battle.AllyIds[0], Sequence[Index], Result, Label))
				{
					break;
				}
				TestTrue(FString::Printf(TEXT("P67 %s 명중"), *Label), Result.HitCheckResult.bHit);
				if (Index == 1)
				{
					TestEqual(FString::Printf(TEXT("P67 %s 적중률"), *Label), Result.HitCheckResult.HitChance, Case.HitChance);
				}
				TestEqual(FString::Printf(TEXT("P67 %s 꽃"), *Label), Result.GajiBloom,
					Index == Case.BloomIndex ? EGajiBloomKind::FocusAccumulation : EGajiBloomKind::None);
				FPartRuntime Root;
				Battle.Runtime->GetPartRuntime(Battle.AllyIds[0], RootId, Root);
				TestEqual(FString::Printf(TEXT("P67 %s 타격 누적"), *Label),
					Root.TypeAccumulations.FindRef(EAttackType::Blunt), Case.Accumulation[Index]);
			}
		}
	}

	// 51 이관: 무기를 든 아군(속도 100)이 적(회피 8·속도 11)을 비필중 공격. 전환 열매 +5 → 73.5.
	FGajiCombatEffects SwitchFruit;
	SwitchFruit.SwitchAccuracyBonus = 5;
	for (const bool bFruit : {false, true})
	{
		const FString Label = bFruit ? TEXT("아군 공격자 전환 열매") : TEXT("아군 공격자 효과 없음");
		const FGajiCombatEffects& Effects = bFruit ? SwitchFruit : FGajiCombatEffects();
		const FP67Battle Battle = Start(Label, {{MakeUnit(100.0f, 0.0f, {HandId}), Effects}},
			{Target, FGajiCombatEffects()}, 50, true);
		FSkillExecutionResult Result;
		if (Battle.Runtime && TestEqual(FString::Printf(TEXT("P67 %s 먼저 행동"), *Label), Battle.ActiveId, Battle.AllyIds[0])
			&& Execute(Battle, Battle.AllyIds[0], Battle.EnemyId, BluntRoll, Result, Label))
		{
			TestEqual(FString::Printf(TEXT("P67 %s 적중률"), *Label), Result.HitCheckResult.HitChance, bFruit ? 73.5f : 68.5f);
			TestEqual(FString::Printf(TEXT("P67 %s 효과 = 입력"), *Label), UnitEffects(Battle, Battle.AllyIds[0]), EffectsText(Effects));
			TestEqual(FString::Printf(TEXT("P67 %s 적 효과 없음"), *Label), UnitEffects(Battle, Battle.EnemyId), NoEffects);
		}
	}

	// 입력 거절: 잎 칸 음수, 방어+속도 동시, 방어+전환 열매 동시
	{
		TArray<FGajiCombatEffects> BadEffects;
		BadEffects.AddDefaulted_GetRef().FocusDefenseBonus = -1;
		BadEffects.AddDefaulted_GetRef().SwitchSpeedBonus = -1;
		FGajiCombatEffects& Both = BadEffects.Add_GetRef(Leaf);
		Both.SwitchSpeedBonus = 1;
		FGajiCombatEffects& Mixed = BadEffects.Add_GetRef(Leaf);
		Mixed.SwitchAccuracyBonus = 5;
		for (int32 Index = 0; Index < BadEffects.Num(); ++Index)
		{
			UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
			UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Runtime);
			FBattleParticipantInput AllyInput;
			AllyInput.Definition = Target;
			AllyInput.PartyEquipmentState = Party;
			AllyInput.CharacterId = FGuid::NewGuid();
			AllyInput.GajiEffects = BadEffects[Index];
			FBattleParticipantInput EnemyInput;
			EnemyInput.Definition = Attacker;
			if (TestTrue(TEXT("P67 거절 준비 등록"), Party->RegisterCharacter(AllyInput.CharacterId, Target)))
			{
				TestFalse(FString::Printf(TEXT("P67 잘못된 가지 입력 %d 거절"), Index), Runtime->StartBattle({AllyInput}, {EnemyInput}, 51));
				TestEqual(TEXT("P67 거절 뒤 전투 시작 전"), Runtime->GetBattlePhase(), EBattlePhase::NotStarted);
			}
		}
	}

	// TC-10: 위 전투들 뒤에도 정의 원본 능력치는 그대로
	TestEqual(TEXT("P67 TC10 대상 정의 방어 10"), Target->Defense, 10.0f);
	TestEqual(TEXT("P67 TC10 대상 정의 속도 11"), Target->Speed, 11.0f);
	TestEqual(TEXT("P67 TC10 공격자 정의 방어 0"), Attacker->Defense, 0.0f);
	TestEqual(TEXT("P67 TC10 공격자 정의 속도 100"), Attacker->Speed, 100.0f);
	return true;
}
#endif
