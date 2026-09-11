#include "PartStateResolver.h"

EPartState FPartStateResolver::Resolve(const FPartStateTransitionInput& Input)
{
	EPartState Candidate = EPartState::Normal;
	if (Input.SlashDefinition.bCanDestroy
		&& Input.SlashAccumulation > Input.SlashDefinition.DestructionResistance)
	{
		Candidate = EPartState::Severed;
	}
	else if (Input.BluntDefinition.bCanDestroy
		&& Input.BluntAccumulation > Input.BluntDefinition.DestructionResistance)
	{
		Candidate = EPartState::Damaged;
	}
	else if (Input.CurrentHP <= 0)
	{
		Candidate = EPartState::Disabled;
	}

	return static_cast<uint8>(Candidate) > static_cast<uint8>(Input.PreviousState)
		? Candidate
		: Input.PreviousState;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Battle/Skills/SkillDefinition.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartStateResolverTest, "ProjectTAL.P10.PartStateResolver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPartStateResolverTest::RunTest(const FString& Parameters)
{
	const auto MakePart = [](const FName PartId, const int32 MaxHP)
	{
		FPartDefinition Part;
		Part.PartId = PartId;
		Part.DisplayName = FText::FromName(PartId);
		Part.MaxHP = MaxHP;
		return Part;
	};
	const auto MakeUnit = [&](const FName PartId, const int32 PartHP, const int32 TotalHP,
		const float Speed)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = TotalHP;
		Unit->Speed = Speed;
		Unit->bUsesActionPoints = true;
		Unit->MaxActionPoints = 10;
		Unit->InitialActionPoints = 10;
		Unit->Parts.Add(MakePart(PartId, PartHP));
		Unit->InitialTargetPartId = PartId;
		return Unit;
	};
	const auto MakeSkill = [](const FName UsagePartId, const EAttackType AttackType,
		const float Damage, const bool bAlwaysHits = true)
	{
		USkillDefinition* Skill = NewObject<USkillDefinition>();
		Skill->SkillId = TEXT("P10TestSkill");
		Skill->DisplayName = FText::FromString(TEXT("P10 Test Skill"));
		Skill->AttackType = AttackType;
		Skill->BaseDamage = Damage;
		Skill->UsageParts.PartIds.Add(UsagePartId);
		Skill->ActionPointCost = 1;
		Skill->bAlwaysHits = bAlwaysHits;
		return Skill;
	};
	const auto StartRuntime = [&](UUnitDefinition* Ally, UUnitDefinition* Enemy, const int32 Seed,
		FGuid& OutAllyId, FGuid& OutEnemyId)
	{
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		FBattleParticipantInput AllyInput;
		AllyInput.Definition = Ally;
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = Enemy;
		if (!Runtime->StartBattle({AllyInput}, {EnemyInput}, Seed))
		{
			return static_cast<UBattleRuntime*>(nullptr);
		}
		OutAllyId = Runtime->GetAllies()[0].UnitInstanceId;
		OutEnemyId = Runtime->GetEnemies()[0].UnitInstanceId;
		return Runtime;
	};
	const auto Execute = [](UBattleRuntime* Runtime, USkillDefinition* Skill, const FGuid UnitId,
		const int32 RoundNumber, const FGuid TargetId, const FName TargetPartId, FSkillExecutionResult& OutResult)
	{
		FSkillExecutionRequest Request;
		Request.Skill = Skill;
		Request.UnitInstanceId = UnitId;
		Request.ExpectedRoundNumber = RoundNumber;
		Request.TargetUnitInstanceId = TargetId;
		Request.TargetPartId = TargetPartId;
		return Runtime->ExecuteSkill(Request, OutResult);
	};

	FPartStateTransitionInput Input;
	Input.CurrentHP = 1;
	Input.BluntDefinition.bCanDestroy = true;
	Input.BluntDefinition.DestructionResistance = 10;
	Input.SlashDefinition.bCanDestroy = true;
	Input.SlashDefinition.DestructionResistance = 20;

	Input.BluntAccumulation = 10;
	TestEqual(TEXT("저항과 같은 누적은 돌파하지 않는다"), FPartStateResolver::Resolve(Input), EPartState::Normal);
	Input.BluntAccumulation = 11;
	TestEqual(TEXT("타격 저항 돌파"), FPartStateResolver::Resolve(Input), EPartState::Damaged);
	Input.SlashAccumulation = 21;
	TestEqual(TEXT("참격을 우선한다"), FPartStateResolver::Resolve(Input), EPartState::Severed);
	Input.SlashDefinition.bCanDestroy = false;
	TestEqual(TEXT("파괴 불가 타입은 누적을 무시한다"), FPartStateResolver::Resolve(Input), EPartState::Damaged);
	Input.BluntDefinition.bCanDestroy = false;
	Input.CurrentHP = 0;
	TestEqual(TEXT("HP 0은 무력화한다"), FPartStateResolver::Resolve(Input), EPartState::Disabled);
	Input.PreviousState = EPartState::Severed;
	TestEqual(TEXT("기존 상태보다 낮아지지 않는다"), FPartStateResolver::Resolve(Input), EPartState::Severed);
	Input.PreviousState = EPartState::Disabled;
	Input.CurrentHP = 1;
	Input.BluntDefinition.bCanDestroy = true;
	Input.BluntAccumulation = 11;
	TestEqual(TEXT("무력화에서 손상으로 올라간다"), FPartStateResolver::Resolve(Input), EPartState::Damaged);
	Input.PreviousState = EPartState::Damaged;
	Input.SlashDefinition.bCanDestroy = true;
	Input.SlashAccumulation = 21;
	TestEqual(TEXT("손상에서 절단으로 올라간다"), FPartStateResolver::Resolve(Input), EPartState::Severed);
	Input.PreviousState = EPartState::Normal;
	Input.CurrentHP = 0;
	TestEqual(TEXT("HP 0과 양쪽 저항 돌파가 동시에 일어나면 절단"), FPartStateResolver::Resolve(Input), EPartState::Severed);
	Input.PreviousState = EPartState::Disabled;
	TestEqual(TEXT("무력화에서 바로 절단으로 올라간다"), FPartStateResolver::Resolve(Input), EPartState::Severed);

	const FName HandId(TEXT("Hand"));
	const FName RootId(TEXT("Root"));
	const FName ChildId(TEXT("Child"));
	const FName GrandchildId(TEXT("Grandchild"));
	const FName AlreadySeveredId(TEXT("AlreadySevered"));
	UUnitDefinition* Ally = MakeUnit(HandId, 10, 100, 100.0f);
	UUnitDefinition* Enemy = MakeUnit(RootId, 30, 100, 0.0f);
	Enemy->Parts.Add(MakePart(ChildId, 10));
	Enemy->Parts.Add(MakePart(GrandchildId, 10));
	Enemy->Parts.Add(MakePart(AlreadySeveredId, 10));
	Enemy->Parts[0].AttackTypes[EAttackType::Slash].bCanDestroy = true;
	Enemy->Parts[0].AttackTypes[EAttackType::Slash].DestructionResistance = 5;
	Enemy->Parts[0].SeveredDependentPartIds = {ChildId, AlreadySeveredId};
	Enemy->Parts[1].SeveredDependentPartIds = {GrandchildId};
	USkillDefinition* SlashSkill = MakeSkill(HandId, EAttackType::Slash, 6.0f);
	SlashSkill->ActionPointCost = 3;
	FGuid AllyId;
	FGuid EnemyId;
	UBattleRuntime* Runtime = StartRuntime(Ally, Enemy, 7, AllyId, EnemyId);
	if (!TestNotNull(TEXT("절단 통합 전투 시작"), Runtime))
	{
		return false;
	}
	TestTrue(TEXT("기존 절단 부위 준비"), Runtime->SetPartState(EnemyId, AlreadySeveredId, EPartState::Severed));
	FGuid ActiveId;
	int32 RoundNumber;
	TestTrue(TEXT("공격자 활성화"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestEqual(TEXT("공격자가 먼저 행동"), ActiveId, AllyId);
	FSkillExecutionResult SeverResult;
	TestTrue(TEXT("절단 공격 실행"), Execute(Runtime, SlashSkill, AllyId, RoundNumber, EnemyId, RootId, SeverResult));
	TestEqual(TEXT("직접 피해 전 HP"), SeverResult.PartStateTransitionResult.PartHPBeforeDirectDamage, 30);
	TestEqual(TEXT("직접 피해 후 HP"), SeverResult.PartStateTransitionResult.PartHPAfterDirectDamage, 24);
	TestEqual(TEXT("절단 추가 차감은 대상 잔여 HP"), SeverResult.PartStateTransitionResult.SeveringAdditionalHPDamage, 24);
	TestEqual(TEXT("최종 상태"), SeverResult.PartStateTransitionResult.FinalState, EPartState::Severed);
	TestEqual(TEXT("새 종속 절단 하나"), SeverResult.PartStateTransitionResult.SeveredDependentPartIds.Num(), 1);
	if (SeverResult.PartStateTransitionResult.SeveredDependentPartIds.Num() == 1)
	{
		TestEqual(TEXT("새 종속 절단 ID"), SeverResult.PartStateTransitionResult.SeveredDependentPartIds[0], ChildId);
	}
	TestTrue(TEXT("상태 계산 단계 완료"), SeverResult.Stages.Contains(ESkillExecutionStage::PartStateCalculated));
	TestFalse(TEXT("P13 전 효과 완료는 false"), SeverResult.bEffectsCalculated);
	TestEqual(TEXT("사망 후에도 행동력 정산"), SeverResult.CommitResult.CurrentActionPoints, 7);
	TestFalse(TEXT("생존한 대상이면 전투 유지"), SeverResult.CommitResult.bBattleEnded);
	FBattleUnitRuntime UnitView;
	TestTrue(TEXT("절단 대상 유닛 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("직접6+대상 잔여24+종속10만 전체 HP에서 차감"), UnitView.CurrentTotalHP, 60);
	FPartRuntime PartView;
	TestTrue(TEXT("대상 부위 조회"), Runtime->GetPartRuntime(EnemyId, RootId, PartView));
	TestEqual(TEXT("대상 HP 0"), PartView.CurrentHP, 0);
	TestTrue(TEXT("직접 종속 조회"), Runtime->GetPartRuntime(EnemyId, ChildId, PartView));
	TestEqual(TEXT("직접 종속 절단"), PartView.State, EPartState::Severed);
	TestTrue(TEXT("손자 조회"), Runtime->GetPartRuntime(EnemyId, GrandchildId, PartView));
	TestEqual(TEXT("종속 목록은 재귀하지 않는다"), PartView.State, EPartState::Normal);
	TestTrue(TEXT("기존 절단 조회"), Runtime->GetPartRuntime(EnemyId, AlreadySeveredId, PartView));
	TestEqual(TEXT("기존 절단 HP는 다시 차감하지 않는다"), PartView.CurrentHP, 10);

	Enemy->MaxTotalHP = 30;
	Runtime = StartRuntime(Ally, Enemy, 9, AllyId, EnemyId);
	if (!TestNotNull(TEXT("중간 사망 전투 시작"), Runtime))
	{
		return false;
	}
	TestTrue(TEXT("중간 사망 기존 절단 준비"), Runtime->SetPartState(EnemyId, AlreadySeveredId, EPartState::Severed));
	TestTrue(TEXT("중간 사망 공격자 활성화"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	FSkillExecutionResult DeathResult;
	TestTrue(TEXT("중간 사망 절단 공격"), Execute(Runtime, SlashSkill, AllyId, RoundNumber, EnemyId, RootId, DeathResult));
	TestTrue(TEXT("사망 뒤에도 직접 종속 조회"), Runtime->GetPartRuntime(EnemyId, ChildId, PartView));
	TestEqual(TEXT("중간 사망 뒤에도 남은 종속 절단"), PartView.State, EPartState::Severed);
	TestEqual(TEXT("중간 사망 뒤에도 행동력 정산"), DeathResult.CommitResult.CurrentActionPoints, 7);
	TestTrue(TEXT("모든 효과와 정산 뒤 전투 종료"), DeathResult.CommitResult.bBattleEnded);

	Ally = MakeUnit(HandId, 10, 100, 100.0f);
	Enemy = MakeUnit(RootId, 1, 100, 0.0f);
	USkillDefinition* DisableSkill = MakeSkill(HandId, EAttackType::Slash, 1.0f);
	Runtime = StartRuntime(Ally, Enemy, 11, AllyId, EnemyId);
	if (!TestNotNull(TEXT("재공격 전투 시작"), Runtime)
		|| !TestTrue(TEXT("재공격 활성화"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	FSkillExecutionResult FirstDisableResult;
	FSkillExecutionResult SecondDisableResult;
	TestTrue(TEXT("HP 0 첫 공격"), Execute(Runtime, DisableSkill, AllyId, RoundNumber, EnemyId, RootId, FirstDisableResult));
	TestEqual(TEXT("HP 0 무력화"), FirstDisableResult.PartStateTransitionResult.FinalState, EPartState::Disabled);
	TestTrue(TEXT("비절단 HP 0 재공격 허용"), Execute(Runtime, DisableSkill, AllyId, RoundNumber, EnemyId, RootId, SecondDisableResult));
	TestFalse(TEXT("재공격은 상태를 낮추거나 다시 올리지 않는다"), SecondDisableResult.PartStateTransitionResult.bTransitioned);
	TestEqual(TEXT("재공격 전후 HP 0"), SecondDisableResult.PartStateTransitionResult.PartHPBeforeDirectDamage, 0);
	TestTrue(TEXT("재공격 대상 유닛 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("HP 0 재공격도 전체 HP를 차감"), UnitView.CurrentTotalHP, 98);
	TestTrue(TEXT("재공격 대상 부위 조회"), Runtime->GetPartRuntime(EnemyId, RootId, PartView));
	TestEqual(TEXT("파괴 불가 타입 누적은 0 유지"), PartView.TypeAccumulations[EAttackType::Slash], 0);

	Ally = MakeUnit(HandId, 10, 100, 100.0f);
	Enemy = MakeUnit(RootId, 1, 100, 0.0f);
	Enemy->Parts[0].AttackTypes[EAttackType::Blunt].bCanDestroy = true;
	Enemy->Parts[0].AttackTypes[EAttackType::Blunt].DestructionResistance = 1;
	Enemy->Parts[0].AttackTypes[EAttackType::Slash].bCanDestroy = true;
	Enemy->Parts[0].AttackTypes[EAttackType::Slash].DestructionResistance = 3;
	USkillDefinition* BluntProgressSkill = MakeSkill(HandId, EAttackType::Blunt, 1.0f);
	USkillDefinition* SlashProgressSkill = MakeSkill(HandId, EAttackType::Slash, 1.0f);
	Runtime = StartRuntime(Ally, Enemy, 13, AllyId, EnemyId);
	if (!TestNotNull(TEXT("누적 재공격 전투 시작"), Runtime)
		|| !TestTrue(TEXT("누적 재공격 활성화"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	FSkillExecutionResult ProgressResult;
	TestTrue(TEXT("누적 경계 첫 공격"), Execute(Runtime, BluntProgressSkill, AllyId, RoundNumber, EnemyId, RootId, ProgressResult));
	TestEqual(TEXT("타격 저항 경계에서는 HP0 무력화"), ProgressResult.PartStateTransitionResult.FinalState, EPartState::Disabled);
	TestTrue(TEXT("누적 경계 재공격"), Execute(Runtime, BluntProgressSkill, AllyId, RoundNumber, EnemyId, RootId, ProgressResult));
	TestEqual(TEXT("타격 누적 증가로 손상"), ProgressResult.PartStateTransitionResult.FinalState, EPartState::Damaged);
	for (int32 SlashIndex = 1; SlashIndex <= 4; ++SlashIndex)
	{
		TestTrue(TEXT("참격 누적 재공격"), Execute(Runtime, SlashProgressSkill, AllyId, RoundNumber,
			EnemyId, RootId, ProgressResult));
	}
	TestEqual(TEXT("HP0에서도 참격 누적 증가로 절단"), ProgressResult.PartStateTransitionResult.FinalState, EPartState::Severed);
	TestTrue(TEXT("누적 최종 부위 조회"), Runtime->GetPartRuntime(EnemyId, RootId, PartView));
	TestEqual(TEXT("타격 누적 2"), PartView.TypeAccumulations[EAttackType::Blunt], 2);
	TestEqual(TEXT("참격 누적 4"), PartView.TypeAccumulations[EAttackType::Slash], 4);

	int32 MissSeed = 0;
	for (; MissSeed < 100; ++MissSeed)
	{
		FRandomStream Stream(MissSeed);
		Stream.RandRange(1, 8);
		Stream.RandRange(1, 8);
		if (Stream.RandRange(1, 100) > 5)
		{
			break;
		}
	}
	Ally = MakeUnit(HandId, 10, 100, 100.0f);
	Ally->Accuracy = 0.0f;
	Enemy = MakeUnit(RootId, 10, 100, 0.0f);
	Enemy->EvasionRate = 1000.0f;
	USkillDefinition* MissSkill = MakeSkill(HandId, EAttackType::Slash, 5.0f, false);
	Runtime = StartRuntime(Ally, Enemy, MissSeed, AllyId, EnemyId);
	if (!TestNotNull(TEXT("빗나감 전투 시작"), Runtime)
		|| !TestTrue(TEXT("빗나감 활성화"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	FSkillExecutionResult MissResult;
	TestTrue(TEXT("빗나감 행동 정산"), Execute(Runtime, MissSkill, AllyId, RoundNumber, EnemyId, RootId, MissResult));
	TestFalse(TEXT("공격 빗나감"), MissResult.HitCheckResult.bHit);
	TestFalse(TEXT("빗나가면 피해 단계 없음"), MissResult.Stages.Contains(ESkillExecutionStage::DamageCalculated));
	TestTrue(TEXT("빗나감 대상 조회"), Runtime->GetPartRuntime(EnemyId, RootId, PartView));
	TestEqual(TEXT("빗나가면 HP 무변경"), PartView.CurrentHP, 10);
	TestEqual(TEXT("빗나가면 상태 무변경"), PartView.State, EPartState::Normal);

	Ally = MakeUnit(HandId, 10, 100, 100.0f);
	Enemy = MakeUnit(RootId, 30, 100, 1000.0f);
	Enemy->Guard.PartId = RootId;
	Enemy->Guard.BaseDamageReduction = 0.5f;
	Enemy->Parts[0].AttackTypes[EAttackType::Blunt].bCanDestroy = true;
	Enemy->Parts[0].AttackTypes[EAttackType::Blunt].DestructionResistance = 5;
	USkillDefinition* BluntSkill = MakeSkill(HandId, EAttackType::Blunt, 12.0f);
	Runtime = StartRuntime(Ally, Enemy, 17, AllyId, EnemyId);
	if (!TestNotNull(TEXT("방어 반영 전투 시작"), Runtime)
		|| !TestTrue(TEXT("방어자 활성화"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	FBattleActionRequest GuardRequest;
	GuardRequest.UnitInstanceId = EnemyId;
	GuardRequest.ExpectedRoundNumber = RoundNumber;
	GuardRequest.Type = EBattleActionType::Guard;
	FActionCommitResult GuardResult;
	TestTrue(TEXT("방어 실행"), Runtime->ExecuteBasicAction(GuardRequest, GuardResult));
	TestTrue(TEXT("공격자 활성화"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	FSkillExecutionResult DamageGuardResult;
	TestTrue(TEXT("방어 부위 손상"), Execute(Runtime, BluntSkill, AllyId, RoundNumber, EnemyId, RootId, DamageGuardResult));
	TestEqual(TEXT("정상 상태 방어로 절반 피해"), DamageGuardResult.DirectDamageResult.FinalDamage, 6);
	float GuardReduction = 0.0f;
	TestTrue(TEXT("변경된 방어율 조회"), Runtime->GetGuardReduction(EnemyId, GuardReduction));
	TestEqual(TEXT("다음 피해는 손상 상태 방어율 사용"), GuardReduction, 0.2f);
	return true;
}
#endif
