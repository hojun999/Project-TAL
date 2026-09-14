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
#include <limits>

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
	Enemy->bCanBleed = true;
	Enemy->Parts.Add(MakePart(ChildId, 10));
	Enemy->Parts[1].bProtectedByDefault = true;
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
	TestTrue(TEXT("상태 효과 계산 완료"), SeverResult.bEffectsCalculated);
	TestEqual(TEXT("직접과 보호 종속 출혈"), SeverResult.DirectResults[0].StatusEffectResults.Num(), 2);
	if (SeverResult.DirectResults[0].StatusEffectResults.Num() == 2)
	{
		TestEqual(TEXT("직접 절단 출혈 Source"), SeverResult.DirectResults[0].StatusEffectResults[0].SourcePartId, RootId);
		TestEqual(TEXT("보호 종속 절단 출혈 Source"), SeverResult.DirectResults[0].StatusEffectResults[1].SourcePartId, ChildId);
		TestTrue(TEXT("직접 절단 확정 출혈"), SeverResult.DirectResults[0].StatusEffectResults[0].bBleedingApplied);
		TestTrue(TEXT("보호 종속 절단 확정 출혈"), SeverResult.DirectResults[0].StatusEffectResults[1].bBleedingApplied);
		TestFalse(TEXT("절단 확정 출혈은 무난수"), SeverResult.DirectResults[0].StatusEffectResults[0].bBleedingRolled);
	}
	TestEqual(TEXT("사망 후에도 행동력 정산"), SeverResult.CommitResult.CurrentActionPoints, 7);
	TestFalse(TEXT("생존한 대상이면 전투 유지"), SeverResult.CommitResult.bBattleEnded);
	FBattleUnitRuntime UnitView;
	TestTrue(TEXT("절단 대상 유닛 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("직접6+대상 잔여24+종속10만 전체 HP에서 차감"), UnitView.CurrentTotalHP, 60);
	TestEqual(TEXT("기존 절단은 제외한 Source별 출혈"), UnitView.Bleeds.Num(), 2);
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

	// P12: 기존 준비 함수와 한 테스트에서 사용 부위 보정 및 다단 회귀를 함께 검사한다.
	const FName OtherHandId(TEXT("OtherHand"));
	const FName UnrelatedId(TEXT("Unrelated"));
	Ally = MakeUnit(HandId, 100, 10000, 100.0f);
	Ally->Accuracy = 100.0f;
	Ally->Parts.Add(MakePart(OtherHandId, 100));
	Ally->Parts.Add(MakePart(UnrelatedId, 100));
	Enemy = MakeUnit(RootId, 10000, 10000, 0.0f);
	USkillDefinition* P12Skill = MakeSkill(HandId, EAttackType::Blunt, 20.0f);
	P12Skill->UsageParts.PartIds.Add(OtherHandId);
	FString P12Error;
	P12Skill->bOverrideBodyStatePenalties = true;
	P12Skill->DisabledPenalty = {0.8f, -5.0f};
	P12Skill->DamagedPenalty = {0.6f, -10.0f};
	TestTrue(TEXT("P12 허용 재정의"), P12Skill->ValidateDefinition(P12Error));
	for (const float BadDamage : {0.0f, 1.0f, -0.1f, std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()})
	{
		P12Skill->DisabledPenalty.DamageMultiplier = BadDamage;
		TestFalse(TEXT("P12 무력화 배율 경계 거절"), P12Skill->ValidateDefinition(P12Error));
	}
	P12Skill->DisabledPenalty = {0.8f, -5.0f};
	for (const float BadAccuracy : {0.0f, 1.0f, -std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()})
	{
		P12Skill->DisabledPenalty.AccuracyModifier = BadAccuracy;
		TestFalse(TEXT("P12 무력화 명중 경계 거절"), P12Skill->ValidateDefinition(P12Error));
	}
	P12Skill->DisabledPenalty = {0.8f, -5.0f};
	for (const float BadDamage : {0.0f, 0.8f, 0.9f, std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()})
	{
		P12Skill->DamagedPenalty = {BadDamage, -10.0f};
		TestFalse(TEXT("P12 손상 배율은 양수이며 무력화보다 낮아야 한다"), P12Skill->ValidateDefinition(P12Error));
	}
	for (const float BadAccuracy : {-5.0f, 0.0f, -std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()})
	{
		P12Skill->DamagedPenalty = {0.6f, BadAccuracy};
		TestFalse(TEXT("P12 손상 명중은 무력화보다 낮아야 한다"), P12Skill->ValidateDefinition(P12Error));
	}
	P12Skill->DamagedPenalty = {0.6f, -10.0f};
	P12Skill->bOverrideBodyStatePenalties = false;

	int32 P12Seed = 0;
	for (; P12Seed < 100; ++P12Seed)
	{
		FRandomStream Probe(P12Seed);
		Probe.RandRange(1, 8);
		Probe.RandRange(1, 8);
		if (Probe.RandRange(1, 100) <= 80)
		{
			break;
		}
	}
	const auto P12Start = [&]()
	{
		Runtime = StartRuntime(Ally, Enemy, P12Seed, AllyId, EnemyId);
		return TestNotNull(TEXT("P12 전투 시작"), Runtime)
			&& TestTrue(TEXT("P12 차례 시작"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	};
	const auto P12Request = [&]()
	{
		FSkillExecutionRequest Request;
		Request.Skill = P12Skill;
		Request.UnitInstanceId = AllyId;
		Request.ExpectedRoundNumber = RoundNumber;
		Request.TargetUnitInstanceId = EnemyId;
		Request.TargetPartId = RootId;
		return Request;
	};
	FSkillExecutionResult P12Result;
	const double P12Multipliers[] = {1.0, 0.75, 0.5};
	const float P12Modifiers[] = {0.0f, -10.0f, -20.0f};
	P12Skill->bAlwaysHits = false;
	for (int32 StateIndex = 0; StateIndex < 3; ++StateIndex)
	{
		if (!P12Start()) { return false; }
		const EPartState UsageState = static_cast<EPartState>(StateIndex);
		TestTrue(TEXT("P12 사용 부위 상태 준비"), Runtime->SetPartState(AllyId, HandId, UsageState));
		if (TestTrue(TEXT("P12 기본 상태 공격"), Runtime->ExecuteSkill(P12Request(), P12Result)))
		{
			TestEqual(TEXT("P12 최악 상태"), P12Result.BodyStateResult.WorstState, UsageState);
			TestEqual(TEXT("P12 원인 부위"), P12Result.BodyStateResult.SourcePartId, HandId);
			TestEqual(TEXT("P12 기본 피해 보정"), P12Result.BodyStateResult.DamageMultiplier, P12Multipliers[StateIndex]);
			TestEqual(TEXT("P12 기본 명중 보정"), P12Result.BodyStateResult.AccuracyModifier, P12Modifiers[StateIndex]);
			TestEqual(TEXT("P12 P08 연결"), P12Result.HitCheckResult.HitChance,
				FMath::Clamp(100.0f + P12Modifiers[StateIndex], 5.0f, 95.0f));
			TestEqual(TEXT("P12 P09 한 번 적용"), P12Result.DirectDamageResult.FinalDamage,
				static_cast<int32>(20.0f * P12Multipliers[StateIndex]));
			TestEqual(TEXT("P12 기본은 두 부위여도 한 타격"), P12Result.DirectResults.Num(), 1);
		}
	}
	P12Skill->bAlwaysHits = true;
	for (int32 StateIndex = 0; StateIndex < 4; ++StateIndex)
	{
		if (!P12Start()) { return false; }
		TestTrue(TEXT("P12 무력화 준비"), Runtime->SetPartState(AllyId, HandId, EPartState::Disabled));
		TestTrue(TEXT("P12 손상 준비"), Runtime->SetPartState(AllyId, OtherHandId, EPartState::Damaged));
		TestTrue(TEXT("P12 무관한 부위 준비"), Runtime->SetPartState(AllyId, UnrelatedId, static_cast<EPartState>(StateIndex)));
		if (TestTrue(TEXT("P12 복수 상태 실행"), Runtime->ExecuteSkill(P12Request(), P12Result)))
		{
			TestEqual(TEXT("P12 최악 하나만 적용"), P12Result.DirectDamageResult.FinalDamage, 10);
			TestEqual(TEXT("P12 손상 부위 선택"), P12Result.BodyStateResult.SourcePartId, OtherHandId);
			TestEqual(TEXT("P12 무관한 부위는 남은 개수에 영향 없음"), P12Result.BodyStateResult.RemainingPartCount, 2);
			TestEqual(TEXT("P12 필중 유지"), P12Result.HitCheckResult.HitChance, 100.0f);
		}
	}
	if (!P12Start()) { return false; }
	P12Skill->bOverrideBodyStatePenalties = true;
	TestTrue(TEXT("P12 재정의 상태 준비"), Runtime->SetPartState(AllyId, HandId, EPartState::Damaged));
	TestTrue(TEXT("P12 동률 상태 준비"), Runtime->SetPartState(AllyId, OtherHandId, EPartState::Damaged));
	TestTrue(TEXT("P12 재정의 실행"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestEqual(TEXT("P12 재정의 한 쌍"), P12Result.BodyStateResult.DamageMultiplier, 0.6);
	TestEqual(TEXT("P12 재정의 명중"), P12Result.BodyStateResult.AccuracyModifier, -10.0f);
	TestEqual(TEXT("P12 동률은 배열 첫 ID"), P12Result.BodyStateResult.SourcePartId, HandId);
	P12Skill->bOverrideBodyStatePenalties = false;

	// 부분 사용과 타격 수 선택은 별개이며 절단만 존재 개수를 줄인다.
	P12Skill->UsageParts.bUseRemainingPartCountAsHitCount = true;
	if (!P12Start()) { return false; }
	TestTrue(TEXT("P12 두 팔 다단"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestEqual(TEXT("P12 두 팔 두 타격"), P12Result.DirectResults.Num(), 2);
	if (P12Result.DirectResults.Num() == 2)
	{
		TestEqual(TEXT("P12 1타 전체 피해"), P12Result.DirectResults[0].DirectDamageResult.FinalDamage, 20);
		TestEqual(TEXT("P12 2타 전체 피해"), P12Result.DirectResults[1].DirectDamageResult.FinalDamage, 20);
		TestEqual(TEXT("P12 2타 인덱스"), P12Result.DirectResults[1].HitIndex, 1);
		TestEqual(TEXT("P12 단일 호환은 첫 난수"), P12Result.HitCheckResult.Roll, P12Result.DirectResults[0].HitCheckResult.Roll);
	}
	TestEqual(TEXT("P12 AP 한 번만 차감"), P12Result.CommitResult.CurrentActionPoints, 9);
	if (!P12Start()) { return false; }
	TestTrue(TEXT("P12 팔 절단 준비"), Runtime->SetPartState(AllyId, HandId, EPartState::Severed));
	TestEqual(TEXT("P12 부분 불허는 한 팔 절단도 거절"), Runtime->CanExecuteSkill(P12Request()), ESkillExecutionFailure::UsagePartsUnavailable);
	P12Skill->UsageParts.bAllowPartialUsage = true;
	P12Skill->UsageParts.MinimumRemainingCount = 2;
	TestEqual(TEXT("P12 최소 개수 미달 거절"), Runtime->CanExecuteSkill(P12Request()), ESkillExecutionFailure::UsagePartsUnavailable);
	P12Skill->UsageParts.MinimumRemainingCount = 1;
	TestTrue(TEXT("P12 부분 허용은 한 타격"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestEqual(TEXT("P12 한 팔 한 타격"), P12Result.DirectResults.Num(), 1);
	TestEqual(TEXT("P12 절단은 남은 팔 성능을 낮추지 않음"), P12Result.BodyStateResult.DamageMultiplier, 1.0);
	TestTrue(TEXT("P12 양팔 절단 준비"), Runtime->SetPartState(AllyId, OtherHandId, EPartState::Severed));
	TestEqual(TEXT("P12 양팔 절단 봉쇄"), Runtime->CanExecuteSkill(P12Request()), ESkillExecutionFailure::UsagePartsUnavailable);
	if (!P12Start()) { return false; }
	P12Skill->UsageParts.bUseRemainingPartCountAsHitCount = false;
	TestTrue(TEXT("P12 부분 허용이어도 기본 한 타격"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestEqual(TEXT("P12 부분 허용과 Hit 선택 독립"), P12Result.DirectResults.Num(), 1);
	P12Skill->UsageParts.bUseRemainingPartCountAsHitCount = true;

	if (!P12Start()) { return false; }
	P12Skill->ActionType = EBattleActionType::BasicAttack;
	P12Skill->ActionPointCost = 0;
	TestTrue(TEXT("P12 기본 공격 AP 준비"), Runtime->ChangeActionPoints(AllyId, -5));
	TestTrue(TEXT("P12 기본 공격 손상 준비"), Runtime->SetPartState(AllyId, HandId, EPartState::Damaged));
	TestTrue(TEXT("P12 기본 공격 다단"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestEqual(TEXT("P12 기본 공격도 같은 몸 보정"), P12Result.DirectDamageResult.FinalDamage, 10);
	TestEqual(TEXT("P12 기본 공격 AP 2 한 번"), P12Result.CommitResult.CurrentActionPoints, 7);
	TestEqual(TEXT("P12 기본 공격 횟수 한 번 소모"), Runtime->CanExecuteSkill(P12Request()), ESkillExecutionFailure::ActionRejected);
	P12Skill->ActionType = EBattleActionType::Skill;
	P12Skill->ActionPointCost = 1;

	Enemy->Parts.Add(MakePart(ChildId, 10000));
	P12Skill->TargetMode = ESkillTargetMode::All;
	if (!P12Start()) { return false; }
	TestTrue(TEXT("P12 전체 대상 다단"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestEqual(TEXT("P12 두 대상 두 타격"), P12Result.DirectResults.Num(), 4);
	for (int32 DirectIndex = 0; DirectIndex < P12Result.DirectResults.Num(); ++DirectIndex)
	{
		TestEqual(TEXT("P12 A1 B1 A2 B2 대상 순서"), P12Result.DirectResults[DirectIndex].TargetPartId,
			DirectIndex % 2 == 0 ? ChildId : RootId);
		TestEqual(TEXT("P12 A1 B1 A2 B2 타격 순서"), P12Result.DirectResults[DirectIndex].HitIndex, DirectIndex / 2);
	}
	TestEqual(TEXT("P12 전체 공격 단일 필드는 비움"), P12Result.HitCheckResult.Roll, 0);

	// 보호·선행 종속 절단·사망은 이후 타격의 난수를 소비하지 않는다.
	for (int32 SkipCase = 0; SkipCase < 3; ++SkipCase)
	{
		Enemy->MaxTotalHP = SkipCase == 2 ? 10 : 50000;
		Enemy->Parts[1].bProtectedByDefault = SkipCase == 0;
		Enemy->Parts[1].AttackTypes[EAttackType::Slash].bCanDestroy = SkipCase == 1;
		Enemy->Parts[1].AttackTypes[EAttackType::Slash].DestructionResistance = 1;
		Enemy->Parts[1].SeveredDependentPartIds = SkipCase == 1 ? TArray<FName>{RootId} : TArray<FName>{};
		P12Skill->AttackType = EAttackType::Slash;
		if (!P12Start()) { return false; }
		FRandomStream Expected(P12Seed);
		Expected.RandRange(1, 8);
		Expected.RandRange(1, 8);
		TestTrue(TEXT("P12 난수 건너뛰기 실행"), Runtime->ExecuteSkill(P12Request(), P12Result));
		int32 AttemptCount = 0;
		for (const FSkillDirectTargetResult& Direct : P12Result.DirectResults)
		{
			if (Direct.Outcome == ESkillTargetOutcome::Hit)
			{
				++AttemptCount;
				TestEqual(TEXT("P12 시도한 직접 대상만 난수 소비"), Direct.HitCheckResult.Roll, Expected.RandRange(1, 100));
			}
			else
			{
				TestEqual(TEXT("P12 건너뛴 직접 대상 난수 없음"), Direct.HitCheckResult.Roll, 0);
			}
		}
		TestEqual(TEXT("P12 보호는 두 번 나머지는 한 번 시도"), AttemptCount, SkipCase == 0 ? 2 : 1);
		if (SkipCase == 1 && P12Result.DirectResults.Num() == 4)
		{
			TestFalse(TEXT("P12 절단 건너뛰기 대상은 생존"), Runtime->IsUnitDead(EnemyId));
			TestEqual(TEXT("P12 종속 절단 부위 건너뛰기"), P12Result.DirectResults[1].Outcome, ESkillTargetOutcome::Severed);
			TestEqual(TEXT("P12 다음 타격 절단 부위 건너뛰기"), P12Result.DirectResults[2].Outcome, ESkillTargetOutcome::Severed);
		}
	}

	// 연결 피해가 방어 부위를 무력화하면 두 번째 타격에 새 Guard를 사용한다.
	Enemy = MakeUnit(RootId, MAX_int32, MAX_int32, 1000.0f);
	Enemy->Parts.Add(MakePart(ChildId, 1));
	Enemy->Parts[0].ConnectedPartIds = {ChildId};
	Enemy->Parts[1].ConnectedPartIds = {RootId};
	Enemy->Parts[0].ConnectionCoefficient = 1.0f;
	Enemy->Guard.PartId = ChildId;
	Enemy->Guard.BaseDamageReduction = 0.5f;
	P12Skill->TargetMode = ESkillTargetMode::Connected;
	P12Skill->AttackType = EAttackType::Blunt;
	const auto P12GuardStart = [&]()
	{
		if (!P12Start()) { return false; }
		FBattleActionRequest Request;
		Request.UnitInstanceId = EnemyId;
		Request.ExpectedRoundNumber = RoundNumber;
		Request.Type = EBattleActionType::Guard;
		FActionCommitResult Commit;
		return TestTrue(TEXT("P12 연결 방어 시작"), Runtime->ExecuteBasicAction(Request, Commit))
			&& TestTrue(TEXT("P12 연결 공격자 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	};
	if (!P12GuardStart()) { return false; }
	TestTrue(TEXT("P12 연결 타격 실행"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestEqual(TEXT("P12 타격별 연결 결과"), P12Result.SecondaryResults.Num(), 2);
	if (P12Result.DirectResults.Num() == 2 && P12Result.SecondaryResults.Num() == 2)
	{
		TestEqual(TEXT("P12 첫 타격 정상 Guard"), P12Result.DirectResults[0].DirectDamageResult.FinalDamage, 10);
		TestEqual(TEXT("P12 연결 후 다음 타격 무력화 Guard"), P12Result.DirectResults[1].DirectDamageResult.FinalDamage, 13);
		TestEqual(TEXT("P12 첫 연결은 남은 HP만"), P12Result.SecondaryResults[0].AppliedDamage, 1);
		TestEqual(TEXT("P12 둘째 연결은 HP0에 추가 차감 없음"), P12Result.SecondaryResults[1].AppliedDamage, 0);
		TestEqual(TEXT("P12 Connected 단일 결과 첫 타격 유지"), P12Result.DirectDamageResult.FinalDamage, 10);
	}
	TestTrue(TEXT("P12 연결 대상 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("P12 계획과 실제 직접 연결 순서 동일"), UnitView.CurrentTotalHP, MAX_int32 - 24);
	TestTrue(TEXT("P13 Secondary는 골절 미발생"), Runtime->GetPartRuntime(EnemyId, ChildId, PartView));
	TestEqual(TEXT("P13 Secondary 골절 없음"), PartView.Fracture.RemainingActivations, 0);
	TestTrue(TEXT("P13 Secondary 출혈 없음"), UnitView.Bleeds.IsEmpty());

	// 첫 타격은 안전하지만 연결 뒤 Guard가 약해져 두 번째 타격이 int32를 넘는다.
	if (!P12GuardStart()) { return false; }
	P12Skill->BaseDamage = 3400000000.0f;
	TestEqual(TEXT("P12 후속 overflow 사전 조회 거절"), Runtime->CanExecuteSkill(P12Request()), ESkillExecutionFailure::InvalidRequest);
	TestFalse(TEXT("P12 후속 overflow 실행 거절"), Runtime->ExecuteSkill(P12Request(), P12Result));
	TestTrue(TEXT("P12 거절 대상 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("P12 거절 Total HP 유지"), UnitView.CurrentTotalHP, MAX_int32);
	TestTrue(TEXT("P12 거절 연결 부위 조회"), Runtime->GetPartRuntime(EnemyId, ChildId, PartView));
	TestEqual(TEXT("P12 거절 연결 HP 유지"), PartView.CurrentHP, 1);
	TestEqual(TEXT("P12 거절 연결 상태 유지"), PartView.State, EPartState::Normal);
	TestTrue(TEXT("P12 거절 행동자 조회"), Runtime->GetUnitRuntime(AllyId, UnitView));
	TestEqual(TEXT("P12 거절 AP 유지"), UnitView.CurrentActionPoints, 10);
	P12Skill->BaseDamage = 20.0f;
	TestEqual(TEXT("P12 유효 사전 조회"), Runtime->CanExecuteSkill(P12Request()), ESkillExecutionFailure::None);
	TestTrue(TEXT("P12 거절 뒤 정상 실행"), Runtime->ExecuteSkill(P12Request(), P12Result));
	FRandomStream P12Expected(P12Seed);
	P12Expected.RandRange(1, 8);
	P12Expected.RandRange(1, 8);
	for (const FSkillDirectTargetResult& Direct : P12Result.DirectResults)
	{
		TestEqual(TEXT("P12 조회와 거절은 원본 난수 유지"), Direct.HitCheckResult.Roll, P12Expected.RandRange(1, 100));
		if (Direct.Outcome == ESkillTargetOutcome::Hit)
		{
			P12Expected.FRand();
		}
	}

	FDirectDamageInput P12DamageInput;
	P12DamageInput.SkillDamage = 100.0;
	P12DamageInput.WeaponOperationModifier = 0.8;
	P12DamageInput.BodyStateModifier = 0.5;
	FDirectDamageResult P12DamageOutput;
	TestTrue(TEXT("P12 P17 별도 입력 재사용"), FBattleDamageCalculator::CalculateDirectDamage(P12DamageInput, P12DamageOutput));
	TestEqual(TEXT("P12 무기 운용 한 번"), P12DamageOutput.AfterWeaponOperationModifier, 80.0);
	TestEqual(TEXT("P12 몸 상태 한 번"), P12DamageOutput.AfterBodyStateModifier, 40.0);
	TestEqual(TEXT("P12 두 원인 독립 피해"), P12DamageOutput.FinalDamage, 40);

	// P13: 타입별 일반 판정은 적중 뒤 필요한 난수만 소비한다.
	Ally = MakeUnit(HandId, 100, 1000, 100.0f);
	Enemy = MakeUnit(RootId, 1000, 1000, 0.0f);
	Enemy->bCanBleed = true;
	Runtime = StartRuntime(Ally, Enemy, 31, AllyId, EnemyId);
	if (!TestNotNull(TEXT("P13 타입별 판정 전투"), Runtime)
		|| !TestTrue(TEXT("P13 타입별 판정 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	USkillDefinition* P13Blunt = MakeSkill(HandId, EAttackType::Blunt, 1.0f);
	P13Blunt->FractureChance = 1.0f;
	P13Blunt->BleedingChance = 1.0f;
	FSkillExecutionResult P13Result;
	TestTrue(TEXT("P13 타격 일반 판정"), Execute(Runtime, P13Blunt, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestTrue(TEXT("P13 타격 골절 난수"), P13Result.DirectResults[0].StatusEffectResults[0].bFractureRolled);
	TestTrue(TEXT("P13 타격 골절 적용"), P13Result.DirectResults[0].StatusEffectResults[0].bFractureApplied);
	TestFalse(TEXT("P13 타격 출혈 교차 타입 차단"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingRolled);
	FRandomStream P13Expected(31);
	P13Expected.RandRange(1, 8);
	P13Expected.RandRange(1, 8);
	TestEqual(TEXT("P13 타격 명중 난수 순서"), P13Result.HitCheckResult.Roll, P13Expected.RandRange(1, 100));
	TestEqual(TEXT("P13 타격 상태 난수 순서"), P13Result.DirectResults[0].StatusEffectResults[0].FractureRoll, P13Expected.FRand());
	FSkillExecutionRequest RejectedP13Request;
	RejectedP13Request.Skill = P13Blunt;
	RejectedP13Request.UnitInstanceId = AllyId;
	RejectedP13Request.ExpectedRoundNumber = RoundNumber;
	RejectedP13Request.TargetUnitInstanceId = EnemyId;
	RejectedP13Request.TargetPartId = RootId;
	P13Blunt->BaseDamage = 3400000000.0f;
	TestEqual(TEXT("P13 뒤쪽 오류 반복 조회1"), Runtime->CanExecuteSkill(RejectedP13Request), ESkillExecutionFailure::InvalidRequest);
	TestEqual(TEXT("P13 뒤쪽 오류 반복 조회2"), Runtime->CanExecuteSkill(RejectedP13Request), ESkillExecutionFailure::InvalidRequest);
	TestFalse(TEXT("P13 뒤쪽 오류 실행 거절"), Runtime->ExecuteSkill(RejectedP13Request, P13Result));
	TestFalse(TEXT("P13 거절은 효과 미완료"), P13Result.bEffectsCalculated);
	TestTrue(TEXT("P13 거절 대상 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("P13 거절 HP 보존"), UnitView.CurrentTotalHP, 999);
	TestEqual(TEXT("P13 거절 골절 보존"), UnitView.Parts[0].Fracture.RemainingActivations, 2);
	TestTrue(TEXT("P13 거절 행동자 조회"), Runtime->GetUnitRuntime(AllyId, UnitView));
	TestEqual(TEXT("P13 거절 AP 보존"), UnitView.CurrentActionPoints, 9);
	P13Blunt->BaseDamage = 1.0f;

	USkillDefinition* P13Slash = MakeSkill(HandId, EAttackType::Slash, 1.0f);
	P13Slash->FractureChance = 1.0f;
	P13Slash->BleedingChance = 1.0f;
	TestTrue(TEXT("P13 참격 일반 판정"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestFalse(TEXT("P13 참격 골절 교차 타입 차단"), P13Result.DirectResults[0].StatusEffectResults[0].bFractureRolled);
	TestTrue(TEXT("P13 참격 출혈 난수"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingRolled);
	TestTrue(TEXT("P13 참격 출혈 적용"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingApplied);
	TestEqual(TEXT("P13 참격 명중 난수 순서"), P13Result.HitCheckResult.Roll, P13Expected.RandRange(1, 100));
	TestEqual(TEXT("P13 참격 상태 난수 순서"), P13Result.DirectResults[0].StatusEffectResults[0].BleedingRoll, P13Expected.FRand());
	TestTrue(TEXT("P13 타입별 상태 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("P13 동일 Source 출혈 하나"), UnitView.Bleeds.Num(), 1);
	TestEqual(TEXT("P13 골절 2회"), UnitView.Parts[0].Fracture.RemainingActivations, 2);
	TestEqual(TEXT("P13 출혈 3회"), UnitView.Bleeds[0].RemainingActivations, 3);

	P13Slash->BleedingChance = 0.0f;
	TestTrue(TEXT("P13 확률 0도 판정"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestTrue(TEXT("P13 확률 0도 난수 소비"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingRolled);
	TestFalse(TEXT("P13 확률 0은 미적용"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingApplied);
	P13Slash->BleedingChance = 0.5f;
	TestTrue(TEXT("P13 중간 확률 판정"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestEqual(TEXT("P13 중간 확률 결과"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingApplied,
		P13Result.DirectResults[0].StatusEffectResults[0].BleedingRoll < 0.5f);

	Enemy = MakeUnit(RootId, 10, 1000, 0.0f);
	Runtime = StartRuntime(Ally, Enemy, 33, AllyId, EnemyId);
	TestNotNull(TEXT("P13 출혈 불가 전투"), Runtime);
	TestTrue(TEXT("P13 출혈 불가 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	P13Slash->BleedingChance = 1.0f;
	TestTrue(TEXT("P13 출혈 불가 일반 공격"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestFalse(TEXT("P13 출혈 불가 일반은 무난수"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingRolled);
	TestFalse(TEXT("P13 출혈 불가 일반은 미적용"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingApplied);
	Enemy->Parts[0].AttackTypes[EAttackType::Slash].bCanDestroy = true;
	Enemy->Parts[0].AttackTypes[EAttackType::Slash].DestructionResistance = 0;
	TestTrue(TEXT("P13 출혈 불가 절단 공격"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestFalse(TEXT("P13 출혈 불가 절단도 무난수"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingRolled);
	TestFalse(TEXT("P13 출혈 불가 절단도 미적용"), P13Result.DirectResults[0].StatusEffectResults[0].bBleedingApplied);
	TestEqual(TEXT("P13 출혈 불가도 절단됨"), P13Result.PartStateTransitionResult.FinalState, EPartState::Severed);
	TestTrue(TEXT("P13 출혈 불가 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestTrue(TEXT("P13 출혈 불가 배열 없음"), UnitView.Bleeds.IsEmpty());

	Ally->Accuracy = 0.0f;
	Enemy->EvasionRate = 1000.0f;
	Runtime = StartRuntime(Ally, Enemy, MissSeed, AllyId, EnemyId);
	TestNotNull(TEXT("P13 Miss 전투"), Runtime);
	TestTrue(TEXT("P13 Miss 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	P13Slash->bAlwaysHits = false;
	TestTrue(TEXT("P13 Miss 실행 성공"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestFalse(TEXT("P13 Miss"), P13Result.HitCheckResult.bHit);
	TestTrue(TEXT("P13 Miss도 효과 계산 완료"), P13Result.bEffectsCalculated);
	TestTrue(TEXT("P13 Miss 상태 난수 없음"), P13Result.DirectResults[0].StatusEffectResults.IsEmpty());

	// Source별 출혈은 같은 Source를 갱신하고 각 최대 HP로 세 차례 피해를 준다.
	Ally = MakeUnit(HandId, 100, 1000, 100.0f);
	Enemy = MakeUnit(RootId, 100, 1000, 0.0f);
	Enemy->bCanBleed = true;
	Enemy->Parts.Add(MakePart(ChildId, 34));
	P13Slash = MakeSkill(HandId, EAttackType::Slash, 1.0f);
	P13Slash->TargetMode = ESkillTargetMode::All;
	P13Slash->BleedingChance = 1.0f;
	Runtime = StartRuntime(Ally, Enemy, 35, AllyId, EnemyId);
	TestNotNull(TEXT("P13 출혈 지속 전투"), Runtime);
	TestTrue(TEXT("P13 출혈 지속 공격자 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestTrue(TEXT("P13 Source별 첫 적용"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	P13Slash->bEndsActivation = true;
	TestTrue(TEXT("P13 같은 Source 갱신"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestTrue(TEXT("P13 출혈 지속 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestEqual(TEXT("P13 독립 Source 둘"), UnitView.Bleeds.Num(), 2);
	TestEqual(TEXT("P13 갱신은 3회"), UnitView.Bleeds[0].RemainingActivations, 3);
	const int32 HPBeforeBleeding = UnitView.CurrentTotalHP;
	for (int32 BleedActivation = 0; BleedActivation < 3; ++BleedActivation)
	{
		TestTrue(TEXT("P13 출혈 대상 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
		TestEqual(TEXT("P13 출혈 대상 ID"), ActiveId, EnemyId);
		TestTrue(TEXT("P13 Source별 3% 올림 피해 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
		TestEqual(TEXT("P13 차례마다 Source별 합산 피해"), UnitView.CurrentTotalHP,
			HPBeforeBleeding - (BleedActivation + 1) * 5);
		FBattleActionRequest EndRequest;
		EndRequest.UnitInstanceId = EnemyId;
		EndRequest.ExpectedRoundNumber = RoundNumber;
		EndRequest.Type = EBattleActionType::EndActivation;
		FActionCommitResult EndResult;
		TestTrue(TEXT("P13 출혈 대상 정상 종료"), Runtime->ExecuteBasicAction(EndRequest, EndResult));
		TestTrue(TEXT("P13 출혈 공격자 다음 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
		EndRequest.UnitInstanceId = AllyId;
		EndRequest.ExpectedRoundNumber = RoundNumber;
		TestTrue(TEXT("P13 출혈 공격자 정상 종료"), Runtime->ExecuteBasicAction(EndRequest, EndResult));
	}
	TestTrue(TEXT("P13 출혈 만료 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestTrue(TEXT("P13 세 번 뒤 출혈 만료"), UnitView.Bleeds.IsEmpty());

	// 골절은 사용 가능한 부위 중 하나라도 있으면 행동마다 한 번만 P12 보정에 합친다.
	Ally = MakeUnit(HandId, 100, 1000, 0.0f);
	Ally->Parts.Add(MakePart(OtherHandId, 100));
	Ally->Parts.Add(MakePart(UnrelatedId, 100));
	Ally->Parts[2].bProtectedByDefault = true;
	Enemy = MakeUnit(RootId, 1000, 1000, 100.0f);
	USkillDefinition* FractureSkill = MakeSkill(RootId, EAttackType::Blunt, 0.0f);
	FractureSkill->TargetMode = ESkillTargetMode::All;
	FractureSkill->FractureChance = 1.0f;
	FractureSkill->bEndsActivation = true;
	Runtime = StartRuntime(Ally, Enemy, 37, AllyId, EnemyId);
	TestNotNull(TEXT("P13 골절 보정 전투"), Runtime);
	TestTrue(TEXT("P13 최악 상태 준비"), Runtime->SetPartState(AllyId, UnrelatedId, EPartState::Damaged));
	TestTrue(TEXT("P13 골절 공격자 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestEqual(TEXT("P13 적이 먼저 행동"), ActiveId, EnemyId);
	TestTrue(TEXT("P13 두 부위 골절"), Execute(Runtime, FractureSkill, EnemyId, RoundNumber, AllyId, HandId, P13Result));
	TestTrue(TEXT("P13 골절 대상 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	USkillDefinition* FracturedAttack = MakeSkill(HandId, EAttackType::Slash, 100.0f);
	FracturedAttack->UsageParts.PartIds.Add(OtherHandId);
	FracturedAttack->UsageParts.PartIds.Add(UnrelatedId);
	TestTrue(TEXT("P13 최악 상태와 다른 골절 공격"), Execute(Runtime, FracturedAttack, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestEqual(TEXT("P13 손상과 골절 결합"), P13Result.BodyStateResult.DamageMultiplier, 0.45);
	TestEqual(TEXT("P13 손상과 골절 명중 결합"), P13Result.BodyStateResult.AccuracyModifier, -25.0f);
	TestEqual(TEXT("P13 두 골절도 행동당 한 번"), P13Result.DirectDamageResult.FinalDamage, 45);
	TestTrue(TEXT("P13 같은 차례 두 번째 행동"), Execute(Runtime, FracturedAttack, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestEqual(TEXT("P13 여러 행동 각각 같은 보정"), P13Result.DirectDamageResult.FinalDamage, 45);
	FracturedAttack->UsageParts.PartIds = {HandId};
	TestTrue(TEXT("P13 골절만 있는 공격"), Execute(Runtime, FracturedAttack, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestEqual(TEXT("P13 기본 피해 100의 정확한 90%"), P13Result.DirectDamageResult.FinalDamage, 90);
	TestTrue(TEXT("P13 골절 지속 조회"), Runtime->GetUnitRuntime(AllyId, UnitView));
	TestEqual(TEXT("P13 같은 차례 여러 행동은 감소 없음"), UnitView.Parts[0].Fracture.RemainingActivations, 2);
	FBattleActionRequest FractureEnd;
	FractureEnd.UnitInstanceId = AllyId;
	FractureEnd.ExpectedRoundNumber = RoundNumber;
	FractureEnd.Type = EBattleActionType::EndActivation;
	FActionCommitResult FractureEndResult;
	TestTrue(TEXT("P13 골절 차례 종료"), Runtime->ExecuteBasicAction(FractureEnd, FractureEndResult));
	TestTrue(TEXT("P13 골절 감소 조회"), Runtime->GetUnitRuntime(AllyId, UnitView));
	TestEqual(TEXT("P13 정상 종료당 골절 한 번 감소"), UnitView.Parts[0].Fracture.RemainingActivations, 1);
	TestTrue(TEXT("P13 골절 갱신 공격자 다음 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestEqual(TEXT("P13 골절 갱신 공격자 ID"), ActiveId, EnemyId);
	TestTrue(TEXT("P13 같은 Source 골절 갱신"), Execute(Runtime, FractureSkill, EnemyId, RoundNumber, AllyId, HandId, P13Result));
	TestTrue(TEXT("P13 골절 갱신 조회"), Runtime->GetUnitRuntime(AllyId, UnitView));
	TestEqual(TEXT("P13 골절 갱신은 2회"), UnitView.Parts[0].Fracture.RemainingActivations, 2);
	TestTrue(TEXT("P13 골절 첫 만료 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	FractureEnd.UnitInstanceId = AllyId;
	FractureEnd.ExpectedRoundNumber = RoundNumber;
	TestTrue(TEXT("P13 골절 첫 만료 종료"), Runtime->ExecuteBasicAction(FractureEnd, FractureEndResult));
	TestTrue(TEXT("P13 골절 사이 공격자 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	FractureEnd.UnitInstanceId = EnemyId;
	FractureEnd.ExpectedRoundNumber = RoundNumber;
	TestTrue(TEXT("P13 골절 사이 공격자 종료"), Runtime->ExecuteBasicAction(FractureEnd, FractureEndResult));
	TestTrue(TEXT("P13 골절 둘째 만료 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	FractureEnd.UnitInstanceId = AllyId;
	FractureEnd.ExpectedRoundNumber = RoundNumber;
	TestTrue(TEXT("P13 골절 둘째 만료 종료"), Runtime->ExecuteBasicAction(FractureEnd, FractureEndResult));
	TestTrue(TEXT("P13 골절 만료 조회"), Runtime->GetUnitRuntime(AllyId, UnitView));
	TestEqual(TEXT("P13 두 번 뒤 골절 만료"), UnitView.Parts[0].Fracture.RemainingActivations, 0);

	// 출혈로 현재 대상이 죽으면 Begin은 실패하고 다음 생존자는 명시적으로 다시 시작한다.
	Ally = MakeUnit(HandId, 100, 1000, 100.0f);
	Enemy = MakeUnit(RootId, 100, 100, 50.0f);
	Enemy->bCanBleed = true;
	UUnitDefinition* Survivor = MakeUnit(ChildId, 100, 100, 0.0f);
	TArray<FBattleParticipantInput> AllyInputs;
	TArray<FBattleParticipantInput> EnemyInputs;
	FBattleParticipantInput Participant;
	Participant.Definition = Ally;
	AllyInputs.Add(Participant);
	Participant.Definition = Enemy;
	EnemyInputs.Add(Participant);
	Participant.Definition = Survivor;
	EnemyInputs.Add(Participant);
	Runtime = NewObject<UBattleRuntime>();
	TestTrue(TEXT("P13 출혈 사망 다수 전투"), Runtime->StartBattle(AllyInputs, EnemyInputs, 39));
	AllyId = Runtime->GetAllies()[0].UnitInstanceId;
	EnemyId = Runtime->GetEnemies()[0].UnitInstanceId;
	const FGuid SurvivorId = Runtime->GetEnemies()[1].UnitInstanceId;
	TestTrue(TEXT("P13 출혈 사망 공격자 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestTrue(TEXT("P13 출혈 사망 HP 준비"), Runtime->ChangeTotalHP(EnemyId, -98));
	P13Slash = MakeSkill(HandId, EAttackType::Slash, 0.0f);
	P13Slash->BleedingChance = 1.0f;
	P13Slash->bEndsActivation = true;
	TestTrue(TEXT("P13 출혈 사망 상태 적용"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestFalse(TEXT("P13 출혈 사망 차례 시작 실패"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestFalse(TEXT("P13 출혈 사망 출력 ID 없음"), ActiveId.IsValid());
	TestEqual(TEXT("P13 출혈 사망 출력 라운드 없음"), RoundNumber, 0);
	TestEqual(TEXT("P13 생존자가 있어 전투 유지"), Runtime->GetBattleResult(), EBattleResult::None);
	TestTrue(TEXT("P13 다음 생존자 명시 시작"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestEqual(TEXT("P13 다음 생존자 ID"), ActiveId, SurvivorId);

	// 마지막 적의 출혈 사망은 승패를 확정하고 FinishBattle이 상태를 정리한다.
	Ally = MakeUnit(HandId, 100, 1000, 100.0f);
	Enemy = MakeUnit(RootId, 100, 100, 0.0f);
	Enemy->bCanBleed = true;
	Runtime = StartRuntime(Ally, Enemy, 41, AllyId, EnemyId);
	TestNotNull(TEXT("P13 마지막 출혈 전투"), Runtime);
	TestTrue(TEXT("P13 마지막 출혈 공격자 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestTrue(TEXT("P13 마지막 출혈 HP 준비"), Runtime->ChangeTotalHP(EnemyId, -98));
	TestTrue(TEXT("P13 마지막 출혈 상태 적용"), Execute(Runtime, P13Slash, AllyId, RoundNumber, EnemyId, RootId, P13Result));
	TestFalse(TEXT("P13 마지막 출혈 차례 시작 실패"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestEqual(TEXT("P13 마지막 출혈 승리"), Runtime->GetBattleResult(), EBattleResult::Victory);
	TestTrue(TEXT("P13 전투 종료 상태 조회"), Runtime->GetUnitRuntime(EnemyId, UnitView));
	TestTrue(TEXT("P13 전투 종료 출혈 정리"), UnitView.Bleeds.IsEmpty());
	TestEqual(TEXT("P13 전투 종료 골절 정리"), UnitView.Parts[0].Fracture.RemainingActivations, 0);
	return true;
}
#endif
