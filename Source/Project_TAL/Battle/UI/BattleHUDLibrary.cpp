#include "BattleHUDLibrary.h"

#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"

namespace
{
	bool HasGreaterRatio(const FBattleHUDDestruction& A, const FBattleHUDDestruction& B)
	{
		const bool AInfinite = A.Threshold == 0 && A.Accumulation > 0;
		const bool BInfinite = B.Threshold == 0 && B.Accumulation > 0;
		if (AInfinite || BInfinite)
		{
			return AInfinite && !BInfinite;
		}
		return int64(A.Accumulation) * FMath::Max(B.Threshold, 1)
			> int64(B.Accumulation) * FMath::Max(A.Threshold, 1);
	}

	FBattleHUDUnit BuildUnit(const FBattleUnitRuntime& Unit, const FGuid& Current,
		bool bHasSelectedType, EAttackType SelectedType)
	{
		FBattleHUDUnit View;
		if (!Unit.Definition) return View;
		View.UnitInstanceId = Unit.UnitInstanceId;
		View.Name = Unit.Definition->DisplayName;
		View.HP = Unit.CurrentTotalHP;
		View.MaxHP = Unit.Definition->MaxTotalHP;
		View.bShowAP = Unit.SlotId.Side == EBattleSide::Ally && Unit.Definition->bUsesActionPoints;
		View.AP = View.bShowAP ? Unit.CurrentActionPoints : 0;
		View.MaxAP = View.bShowAP ? Unit.MaxActionPoints : 0;
		View.bCurrent = Unit.UnitInstanceId == Current;
		View.bDead = Unit.IsDead();
		View.WeaponDamageMultiplier = Unit.EquipmentSnapshot.WeaponDamageMultiplier;
		View.WeaponAccuracyModifier = Unit.EquipmentSnapshot.WeaponAccuracyModifier;
		for (const FPartRuntime& Part : Unit.Parts)
		{
			const FPartDefinition* Definition = Unit.Definition->FindPartDefinition(Part.PartId);
			if (!Definition) continue;
			FBattleHUDPart& PartView = View.Parts.AddDefaulted_GetRef();
			PartView.PartId = Part.PartId;
			PartView.Name = Definition->DisplayName;
			PartView.HP = Part.CurrentHP;
			PartView.MaxHP = Definition->MaxHP;
			PartView.State = Part.State;
			PartView.bProtected = Part.bProtected;
			Unit.Definition->GetPartBaseDefense(Part.PartId, PartView.BaseDefense);
			PartView.SnapshotDefense = Unit.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(Part.PartId);
			PartView.EffectiveDefense = PartView.BaseDefense + PartView.SnapshotDefense;
			// Blunt를 먼저 넣고 엄격히 큰 비율만 교체하여 동률 규칙을 유지한다.
			for (const EAttackType Type : {EAttackType::Blunt, EAttackType::Slash})
			{
				const FPartTypeDefinition* TypeDefinition = Definition->AttackTypes.Find(Type);
				if (!TypeDefinition) continue;
				FBattleHUDDestruction& Destruction = PartView.Destruction.AddDefaulted_GetRef();
				Destruction.Type = Type;
				Destruction.bCanDestroy = TypeDefinition->bCanDestroy;
				Destruction.Accumulation = Part.TypeAccumulations.FindRef(Type);
				Destruction.Threshold = TypeDefinition->DestructionResistance;
				Destruction.BarFraction = Destruction.Threshold > 0
					? FMath::Clamp(float(Destruction.Accumulation) / Destruction.Threshold, 0.0f, 1.0f)
					: (Destruction.Accumulation > 0 ? 1.0f : 0.0f);
				if (Destruction.bCanDestroy && (PartView.PrimaryDestructionIndex == INDEX_NONE
					|| HasGreaterRatio(Destruction, PartView.Destruction[PartView.PrimaryDestructionIndex])))
				{
					PartView.PrimaryDestructionIndex = PartView.Destruction.Num() - 1;
				}
			}
			if (bHasSelectedType)
			{
				const int32 SelectedIndex = PartView.Destruction.IndexOfByPredicate([SelectedType](const auto& Type)
				{
					return Type.Type == SelectedType && Type.bCanDestroy;
				});
				if (SelectedIndex != INDEX_NONE) PartView.PrimaryDestructionIndex = SelectedIndex;
			}
		}
		return View;
	}
}

FBattleHUDFrame UBattleHUDLibrary::BuildHUDFrame(const UBattleRuntime* Runtime, FGuid ActingUnitId,
	FGuid SelectedEnemyId, FName SelectedPartId, const TArray<USkillDefinition*>& CandidateSkills,
	USkillDefinition* SelectedSkill)
{
	FBattleHUDFrame Frame;
	if (!IsValid(Runtime)) return Frame;
	FBattleRoundState Round;
	FGuid Current;
	Runtime->GetCurrentRoundView(Round, Current);
	Frame.RoundNumber = Round.RoundNumber;
	Frame.CurrentUnitInstanceId = Round.bActivationInProgress ? Current : FGuid();
	EAttackType SelectedType = EAttackType::Blunt;
	const bool bHasSelectedType = Runtime->GetSkillAttackType(ActingUnitId, SelectedSkill, SelectedType);
	for (const FBattleUnitRuntime& Unit : Runtime->GetAllies())
	{
		Frame.Allies.Add(BuildUnit(Unit, Frame.CurrentUnitInstanceId, false, EAttackType::Blunt));
	}
	for (const FBattleUnitRuntime& Unit : Runtime->GetEnemies())
	{
		Frame.Enemies.Add(BuildUnit(Unit, Frame.CurrentUnitInstanceId, false, EAttackType::Blunt));
	}
	const FBattleUnitRuntime* Enemy = Runtime->FindUnitRuntime(SelectedEnemyId);
	if (Enemy && Enemy->SlotId.Side == EBattleSide::Enemy)
	{
		Frame.SelectedEnemy = BuildUnit(*Enemy, Frame.CurrentUnitInstanceId, bHasSelectedType, SelectedType);
		if (Enemy->FindPart(SelectedPartId)) Frame.SelectedPartId = SelectedPartId;
	}
	for (int32 Index = 0; Index < Round.OrderedEntries.Num(); ++Index)
	{
		const FRoundOrderEntry& Entry = Round.OrderedEntries[Index];
		const FBattleUnitRuntime* Unit = Runtime->FindUnitRuntime(Entry.UnitInstanceId);
		if (!Unit || !Unit->Definition || Unit->IsDead()) continue;
		FBattleHUDOrderEntry& View = Frame.Order.AddDefaulted_GetRef();
		View.UnitInstanceId = Entry.UnitInstanceId;
		View.Name = Unit->Definition->DisplayName;
		View.FinalSpeed = Entry.FinalSpeed;
		View.bCurrent = Entry.UnitInstanceId == Frame.CurrentUnitInstanceId;
		View.bCompleted = Index < Round.CurrentEntryIndex;
	}
	for (USkillDefinition* Skill : CandidateSkills)
	{
		FBattleHUDAction& Action = Frame.Actions.AddDefaulted_GetRef();
		FSkillExecutionRequest Request;
		Request.UnitInstanceId = ActingUnitId;
		Request.ExpectedRoundNumber = Round.RoundNumber;
		Request.TargetUnitInstanceId = SelectedEnemyId;
		Request.TargetPartId = SelectedPartId;
		Request.Skill = Skill;
		if (Skill)
		{
			Action.Type = Skill->ActionType;
			Action.SkillId = Skill->SkillId;
			Action.Name = Skill->DisplayName;
			Action.APCost = Skill->ActionPointCost;
		}
		Action.SkillFailure = Runtime->QuerySkillAvailability(Request, Action.ActionFailure);
		Action.bAvailable = Action.SkillFailure == ESkillExecutionFailure::None;
		Action.Reason = GetFailureText(Action.SkillFailure, Action.ActionFailure);
	}
	for (const EBattleActionType Type : {EBattleActionType::Guard, EBattleActionType::Wait, EBattleActionType::EndActivation})
	{
		FBattleHUDAction& Action = Frame.Actions.AddDefaulted_GetRef();
		Action.Type = Type;
		Action.Name = FText::FromString(Type == EBattleActionType::Guard ? TEXT("방어")
			: Type == EBattleActionType::Wait ? TEXT("대기") : TEXT("차례 종료"));
		Action.APCost = Type == EBattleActionType::Guard ? 1 : 0;
		FBattleActionRequest Request;
		Request.UnitInstanceId = ActingUnitId;
		Request.ExpectedRoundNumber = Round.RoundNumber;
		Request.Type = Type;
		Action.ActionFailure = Runtime->CanExecuteAction(Request);
		Action.bAvailable = Action.ActionFailure == EBattleActionFailure::None;
		Action.Reason = GetFailureText(Action.SkillFailure, Action.ActionFailure);
	}
	return Frame;
}

FText UBattleHUDLibrary::GetFailureText(ESkillExecutionFailure SkillFailure, EBattleActionFailure ActionFailure)
{
	if (SkillFailure == ESkillExecutionFailure::ActionRejected || SkillFailure == ESkillExecutionFailure::None)
	{
		switch (ActionFailure)
		{
		case EBattleActionFailure::None: return FText::GetEmpty();
		case EBattleActionFailure::BattleUnavailable: return FText::FromString(TEXT("진행 중인 전투 없음"));
		case EBattleActionFailure::ActionInProgress: return FText::FromString(TEXT("행동 처리 중"));
		case EBattleActionFailure::InvalidActivation: return FText::FromString(TEXT("현재 행동 차례가 아님"));
		case EBattleActionFailure::UnitUnavailable: return FText::FromString(TEXT("행동할 유닛 없음"));
		case EBattleActionFailure::BasicAttackAlreadyUsed: return FText::FromString(TEXT("기본공격 이미 사용"));
		case EBattleActionFailure::InsufficientActionPoints: return FText::FromString(TEXT("AP 부족"));
		case EBattleActionFailure::GuardUnavailable: return FText::FromString(TEXT("방어 부위 없음 또는 절단"));
		default: return FText::FromString(TEXT("유효하지 않은 행동 요청"));
		}
	}
	switch (SkillFailure)
	{
	case ESkillExecutionFailure::InvalidDefinition: return FText::FromString(TEXT("유효하지 않은 스킬 정의"));
	case ESkillExecutionFailure::UsagePartsUnavailable: return FText::FromString(TEXT("사용 부위 또는 무기 운용 불가"));
	case ESkillExecutionFailure::InvalidTarget: return FText::FromString(TEXT("유효한 적 대상 없음"));
	case ESkillExecutionFailure::TargetPartUnavailable: return FText::FromString(TEXT("대상 부위 없음 또는 절단"));
	case ESkillExecutionFailure::Protected: return FText::FromString(TEXT("보호됨"));
	case ESkillExecutionFailure::UnsupportedTargetMode: return FText::FromString(TEXT("지원하지 않는 대상 방식"));
	default: return FText::FromString(TEXT("유효하지 않은 스킬 요청"));
	}
}

FText UBattleHUDLibrary::BuildActionFeedback(const FActionCommitResult& Result)
{
	if (Result.Failure != EBattleActionFailure::None) return GetFailureText(ESkillExecutionFailure::None, Result.Failure);
	return FText::FromString(FString::Printf(TEXT("행동 완료 / AP 변화 %+d / 현재 %d%s%s"),
		Result.ActionPointDelta, Result.CurrentActionPoints, Result.bActivationEnded ? TEXT(" / 차례 종료") : TEXT(""),
		Result.bBattleEnded ? TEXT(" / 전투 종료") : TEXT("")));
}

FText UBattleHUDLibrary::BuildSkillFeedback(const FSkillExecutionResult& Result)
{
	if (Result.Failure != ESkillExecutionFailure::None) return GetFailureText(Result.Failure, Result.CommitResult.Failure);
	if (!Result.bEffectsCalculated) return FText::GetEmpty();
	FString Text;
	for (const FSkillDirectTargetResult& Hit : Result.DirectResults)
	{
		const TCHAR* Outcome = Hit.Outcome == ESkillTargetOutcome::Hit ? TEXT("명중")
			: Hit.Outcome == ESkillTargetOutcome::Miss ? TEXT("빗나감")
			: Hit.Outcome == ESkillTargetOutcome::Protected ? TEXT("보호")
			: Hit.Outcome == ESkillTargetOutcome::Severed ? TEXT("이미 절단") : TEXT("이미 사망");
		Text += FString::Printf(TEXT("%s / %s / 타격 %d: %s, 직접 피해 %d\n"),
			*Hit.TargetUnitInstanceId.ToString(), *Hit.TargetPartId.ToString(), Hit.HitIndex + 1, Outcome,
			Hit.DirectDamageResult.FinalDamage);
		const FPartStateTransitionResult& Transition = Hit.PartStateTransitionResult;
		if (Transition.bTransitioned)
		{
			Text += FString::Printf(TEXT("상태 %s → %s / 절단 추가 HP 피해 %d\n"),
				*StaticEnum<EPartState>()->GetNameStringByValue(int64(Transition.PreviousState)),
				*StaticEnum<EPartState>()->GetNameStringByValue(int64(Transition.FinalState)), Transition.SeveringAdditionalHPDamage);
		}
		for (FName PartId : Transition.SeveredDependentPartIds)
		{
			Text += FString::Printf(TEXT("종속 부위 %s: 절단\n"), *PartId.ToString());
		}
	}
	for (const FSecondaryDamageResult& Secondary : Result.SecondaryResults)
	{
		Text += FString::Printf(TEXT("2차 %s → %s: 적용 피해 %d%s\n"), *Secondary.StartingPartId.ToString(),
			*Secondary.ReceiverPartId.ToString(), Secondary.AppliedDamage, Secondary.bProtected ? TEXT(" (보호)") : TEXT(""));
	}
	Text += BuildActionFeedback(Result.CommitResult).ToString();
	return FText::FromString(Text);
}
