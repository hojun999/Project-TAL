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
#include "Battle/Equipment/WeaponOperationResolver.h"
#include "Battle/Equipment/EquipmentSnapshotBuilder.h"
#include "Equipment/EquipmentDefinition.h"
#include "Equipment/EquipmentTypes.h"
#include "Equipment/PartyEquipmentState.h"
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
	const auto EquipTestWeapon = [](UPartyEquipmentState* PartyState, const FGuid CharacterId,
		UUnitDefinition* Unit)
	{
		const FName ClassId(TEXT("P18TestWeapon"));
		Unit->AllowedWeaponClassIds.AddUnique(ClassId);
		UEquipmentDefinition* Weapon = NewObject<UEquipmentDefinition>(PartyState);
		Weapon->EquipmentId = TEXT("P18TestWeapon");
		Weapon->DisplayName = FText::FromString(TEXT("P18 Test Weapon"));
		Weapon->WeaponData.WeaponClassId = ClassId;
		Weapon->WeaponData.DamageMultiplier = 1.0f;
		Weapon->WeaponData.AccuracyModifier = 0.0f;
		Weapon->WeaponData.OperationProfile.PrimaryPartIds = {Unit->Parts[0].PartId};
		FEquipmentInstance Instance;
		return PartyState->CreateAndAddEquipment(Weapon, Instance)
			&& PartyState->TryEquip(CharacterId, EEquipmentSlot::MainHand,
				Instance.EquipmentInstanceId).bSuccess;
	};
	const auto StartRuntime = [&](UUnitDefinition* Ally, UUnitDefinition* Enemy, const int32 Seed,
		FGuid& OutAllyId, FGuid& OutEnemyId)
	{
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		UPartyEquipmentState* PartyState = NewObject<UPartyEquipmentState>(Runtime);
		const FGuid CharacterId = FGuid::NewGuid();
		if (!PartyState->RegisterCharacter(CharacterId, Ally))
		{
			return static_cast<UBattleRuntime*>(nullptr);
		}
		if (!EquipTestWeapon(PartyState, CharacterId, Ally))
		{
			return static_cast<UBattleRuntime*>(nullptr);
		}
		FBattleParticipantInput AllyInput;
		AllyInput.Definition = Ally;
		AllyInput.PartyEquipmentState = PartyState;
		AllyInput.CharacterId = CharacterId;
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
		if (Stream.RandRange(1, 1000) > 50)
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
		if (Probe.RandRange(1, 1000) <= 800)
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
				TestEqual(TEXT("P12 시도한 직접 대상만 난수 소비"), Direct.HitCheckResult.Roll, Expected.RandRange(1, 1000));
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
		TestEqual(TEXT("P12 조회와 거절은 원본 난수 유지"), Direct.HitCheckResult.Roll, P12Expected.RandRange(1, 1000));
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
	TestEqual(TEXT("P13 타격 명중 난수 순서"), P13Result.HitCheckResult.Roll, P13Expected.RandRange(1, 1000));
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
	TestEqual(TEXT("P13 참격 명중 난수 순서"), P13Result.HitCheckResult.Roll, P13Expected.RandRange(1, 1000));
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
	UPartyEquipmentState* MultiPartyState = NewObject<UPartyEquipmentState>();
	Participant.Definition = Ally;
	Participant.PartyEquipmentState = MultiPartyState;
	Participant.CharacterId = FGuid::NewGuid();
	TestTrue(TEXT("P13 다수 전투 아군 등록"), MultiPartyState->RegisterCharacter(Participant.CharacterId, Ally));
	TestTrue(TEXT("P13 다수 전투 아군 무기"), EquipTestWeapon(MultiPartyState, Participant.CharacterId, Ally));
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

	// P14: 비활성 Weight는 정의에 남길 수 있고 런타임 후보에서만 제외한다.
	Ally = MakeUnit(HandId, 10000, 10000, 100.0f);
	Ally->Accuracy = 100.0f;
	Ally->Parts.Add(MakePart(OtherHandId, 10000));
	Enemy = MakeUnit(RootId, 10000, 10000, 0.0f);
	Enemy->bUsesActionPoints = false;
	Enemy->MaxActionPoints = 0;
	Enemy->InitialActionPoints = 0;
	Enemy->Accuracy = 150.0f;
	USkillDefinition* MimicSkill = MakeSkill(RootId, EAttackType::Blunt, 999.0f);
	MimicSkill->HitChanceModifier = 99.0f;
	MimicSkill->bAlwaysHits = true;
	MimicSkill->bOverrideBodyStatePenalties = true;
	MimicSkill->DisabledPenalty = {0.75f, -1.0f};
	MimicSkill->DamagedPenalty = {0.50f, -2.0f};
	FAIActionDefinition MimicAction;
	MimicAction.Source = EAIActionSource::Mimic;
	MimicAction.Skill = MimicSkill;
	MimicAction.Weight = 20;
	Enemy->AIActionOptions.Add(MimicAction);
	FString P14Error;
	TestTrue(TEXT("P14 AI 정의 유효"), Enemy->ValidateDefinition(P14Error));
	Enemy->AIActionOptions[0].Weight = 0;
	TestTrue(TEXT("P14 Weight 0 비활성 허용"), Enemy->ValidateDefinition(P14Error));
	Enemy->AIActionOptions[0].Weight = -1;
	TestTrue(TEXT("P14 음수 Weight 비활성 허용"), Enemy->ValidateDefinition(P14Error));
	Enemy->AIActionOptions[0].Weight = 20;
	Enemy->AIActionOptions[0].RemainingUsagePartCountWeights.Add(1, 0);
	TestTrue(TEXT("P14 명시 Override 0 비활성 허용"), Enemy->ValidateDefinition(P14Error));
	Enemy->AIActionOptions[0].RemainingUsagePartCountWeights.Add(2, 1);
	TestFalse(TEXT("P14 사용 부위 수 밖 Weight 키 거절"), Enemy->ValidateDefinition(P14Error));
	Enemy->AIActionOptions[0].RemainingUsagePartCountWeights.Reset();

	// 마지막 사용 예정 타격 수 2를 같은 정의 위치에서 1로 갱신하고 모방한다.
	USkillDefinition* RecordedSkill = MakeSkill(HandId, EAttackType::Slash, 100.0f);
	RecordedSkill->UsageParts.PartIds.Add(OtherHandId);
	RecordedSkill->UsageParts.bAllowPartialUsage = true;
	RecordedSkill->UsageParts.MinimumRemainingCount = 1;
	RecordedSkill->UsageParts.bUseRemainingPartCountAsHitCount = true;
	RecordedSkill->HitChanceModifier = -100.0f;
	RecordedSkill->bAlwaysHits = true;
	RecordedSkill->bEndsActivation = false;
	const int32 P14Seed = 43;
	Runtime = StartRuntime(Ally, Enemy, P14Seed, AllyId, EnemyId);
	if (!TestNotNull(TEXT("P14 모방 전투 시작"), Runtime)
		|| !TestTrue(TEXT("P14 플레이어 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	TestTrue(TEXT("P14 모방 머리 손상 준비"), Runtime->SetPartState(EnemyId, RootId, EPartState::Damaged));
	FSkillExecutionResult P14PlayerResult;
	TestTrue(TEXT("P14 두 팔 공격 기록"), Execute(Runtime, RecordedSkill, AllyId, RoundNumber,
		EnemyId, RootId, P14PlayerResult));
	if (!TestEqual(TEXT("P14 첫 기록 한 건"), Runtime->GetRecordedPlayerAttacks().Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("P14 예정 타격 수 2 기록"), Runtime->GetRecordedPlayerAttacks()[0].HitCount, 2);
	TestTrue(TEXT("P14 플레이어 한 팔 절단"), Runtime->SetPartState(AllyId, OtherHandId, EPartState::Severed));
	TestTrue(TEXT("P14 같은 스킬 한 팔 재사용"), Execute(Runtime, RecordedSkill, AllyId, RoundNumber,
		EnemyId, RootId, P14PlayerResult));
	TestEqual(TEXT("P14 같은 정의 한 건 유지"), Runtime->GetRecordedPlayerAttacks().Num(), 1);
	TestEqual(TEXT("P14 예정 타격 수 1 갱신"), Runtime->GetRecordedPlayerAttacks()[0].HitCount, 1);
	FBattleActionRequest P14EndRequest;
	P14EndRequest.UnitInstanceId = AllyId;
	P14EndRequest.ExpectedRoundNumber = RoundNumber;
	P14EndRequest.Type = EBattleActionType::EndActivation;
	FActionCommitResult P14EndResult;
	TestTrue(TEXT("P14 플레이어 차례 종료"), Runtime->ExecuteBasicAction(P14EndRequest, P14EndResult));
	TestTrue(TEXT("P14 적 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
	FAIActionDecision P14Decision;
	TestTrue(TEXT("P14 모방 실행"), Runtime->RunEnemyActivation(EnemyId, RoundNumber, P14Decision));
	TestEqual(TEXT("P14 Decision 공격자 ID"), P14Decision.UnitInstanceId, EnemyId);
	TestEqual(TEXT("P14 모방 원본 식별"), P14Decision.MimickedDefinition.Get(), RecordedSkill);
	if (TestEqual(TEXT("P14 갱신 HitCount 1 사용"), P14Decision.SkillResult.DirectResults.Num(), 1))
	{
		TestEqual(TEXT("P14 플레이어 명중·필중 미복사"),
			P14Decision.SkillResult.DirectResults[0].HitCheckResult.HitChance, 95.0f);
		if (P14Decision.SkillResult.DirectResults[0].Outcome == ESkillTargetOutcome::Hit)
		{
			TestEqual(TEXT("P14 기록 피해 80% 뒤 머리 보정"),
				P14Decision.SkillResult.DirectResults[0].DirectDamageResult.FinalDamage, 40);
		}
	}
	TestEqual(TEXT("P14 자신의 머리 최악 상태"), P14Decision.SkillResult.BodyStateResult.WorstState, EPartState::Damaged);
	TestEqual(TEXT("P14 자신의 머리 피해 보정"), P14Decision.SkillResult.BodyStateResult.DamageMultiplier, 0.5);
	FRandomStream P14Expected(P14Seed);
	P14Expected.RandRange(1, 8);
	P14Expected.RandRange(1, 8);
	P14Expected.RandRange(1, 1000);
	P14Expected.RandRange(1, 1000);
	P14Expected.RandRange(1, 1000);
	TestEqual(TEXT("P14 행동 난수 순서"), P14Decision.ActionRoll, P14Expected.RandRange(1, 20));
	TestEqual(TEXT("P14 기록 난수 순서"), P14Decision.MimicRecordRoll, P14Expected.RandRange(0, 0));
	TestEqual(TEXT("P14 유닛 난수 순서"), P14Decision.TargetUnitRoll, P14Expected.RandRange(0, 0));
	TestEqual(TEXT("P14 부위 난수 순서"), P14Decision.TargetPartRoll, P14Expected.RandRange(0, 0));
	if (!P14Decision.SkillResult.DirectResults.IsEmpty())
	{
		TestEqual(TEXT("P14 선택 뒤 기존 명중 난수"),
			P14Decision.SkillResult.DirectResults[0].HitCheckResult.Roll, P14Expected.RandRange(1, 1000));
	}
	Runtime = StartRuntime(Ally, Enemy, P14Seed, AllyId, EnemyId);
	if (!TestNotNull(TEXT("P14 새 전투 시작"), Runtime))
	{
		return false;
	}
	TestTrue(TEXT("P14 새 전투 기록 비움"), Runtime->GetRecordedPlayerAttacks().IsEmpty());

	// 기록이 없으면 모방을 제외하고 Wait한다.
	Ally = MakeUnit(HandId, 100, 100, 0.0f);
	Enemy = MakeUnit(RootId, 100, 100, 100.0f);
	Enemy->bUsesActionPoints = false;
	Enemy->MaxActionPoints = 0;
	Enemy->InitialActionPoints = 0;
	Enemy->AIActionOptions.Add(MimicAction);
	Runtime = StartRuntime(Ally, Enemy, 44, AllyId, EnemyId);
	if (!TestNotNull(TEXT("P14 무기록 전투"), Runtime)
		|| !TestTrue(TEXT("P14 무기록 적 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	TestTrue(TEXT("P14 무기록 Wait"), Runtime->RunEnemyActivation(EnemyId, RoundNumber, P14Decision));
	TestTrue(TEXT("P14 무기록 후보 제외"), P14Decision.bWaited);
	TestEqual(TEXT("P14 Wait 공격자 ID"), P14Decision.UnitInstanceId, EnemyId);

	// 같은 정의의 적 둘은 공용 기록을 읽되 각 런타임 부위 상태와 공격자 ID를 유지한다.
	Ally = MakeUnit(HandId, 1000, 1000, 100.0f);
	Enemy = MakeUnit(RootId, 1000, 1000, 0.0f);
	Enemy->Parts.Add(MakePart(OtherHandId, 1000));
	Enemy->bUsesActionPoints = false;
	Enemy->MaxActionPoints = 0;
	Enemy->InitialActionPoints = 0;
	MimicSkill = MakeSkill(RootId, EAttackType::Slash, 0.0f);
	MimicAction.Skill = MimicSkill;
	Enemy->AIActionOptions.Add(MimicAction);
	UBattleRuntime* SharedRuntime = NewObject<UBattleRuntime>();
	FBattleParticipantInput P14AllyInput;
	P14AllyInput.Definition = Ally;
	P14AllyInput.PartyEquipmentState = NewObject<UPartyEquipmentState>(SharedRuntime);
	P14AllyInput.CharacterId = FGuid::NewGuid();
	TestTrue(TEXT("P14 동일 정의 아군 등록"),
		P14AllyInput.PartyEquipmentState->RegisterCharacter(P14AllyInput.CharacterId, Ally));
	TestTrue(TEXT("P14 동일 정의 아군 무기"),
		EquipTestWeapon(P14AllyInput.PartyEquipmentState, P14AllyInput.CharacterId, Ally));
	FBattleParticipantInput P14EnemyInput;
	P14EnemyInput.Definition = Enemy;
	if (!TestTrue(TEXT("P14 동일 정의 적 둘 전투"),
		SharedRuntime->StartBattle({P14AllyInput}, {P14EnemyInput, P14EnemyInput}, 4))
		|| !TestEqual(TEXT("P14 적 둘 생성"), SharedRuntime->GetEnemies().Num(), 2))
	{
		return false;
	}
	AllyId = SharedRuntime->GetAllies()[0].UnitInstanceId;
	const FGuid EnemyOneId = SharedRuntime->GetEnemies()[0].UnitInstanceId;
	const FGuid EnemyTwoId = SharedRuntime->GetEnemies()[1].UnitInstanceId;
	USkillDefinition* FirstRecordSkill = MakeSkill(HandId, EAttackType::Slash, 0.0f);
	USkillDefinition* SecondRecordSkill = MakeSkill(HandId, EAttackType::Slash, 0.0f);
	FirstRecordSkill->bEndsActivation = false;
	SecondRecordSkill->bEndsActivation = false;
	TestTrue(TEXT("P14 공용 기록 플레이어 차례"), SharedRuntime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestTrue(TEXT("P14 첫 스킬 기록"), Execute(SharedRuntime, FirstRecordSkill, AllyId, RoundNumber,
		EnemyOneId, RootId, P14PlayerResult));
	TestTrue(TEXT("P14 둘째 스킬 기록"), Execute(SharedRuntime, SecondRecordSkill, AllyId, RoundNumber,
		EnemyOneId, RootId, P14PlayerResult));
	TestTrue(TEXT("P14 첫 스킬 반복 갱신"), Execute(SharedRuntime, FirstRecordSkill, AllyId, RoundNumber,
		EnemyOneId, RootId, P14PlayerResult));
	TestEqual(TEXT("P14 반복 사용도 기록 두 건"), SharedRuntime->GetRecordedPlayerAttacks().Num(), 2);
	P14EndRequest.UnitInstanceId = AllyId;
	P14EndRequest.ExpectedRoundNumber = RoundNumber;
	TestTrue(TEXT("P14 기록 차례 종료"), SharedRuntime->ExecuteBasicAction(P14EndRequest, P14EndResult));
	TestTrue(TEXT("P14 첫 적 팔 절단"), SharedRuntime->SetPartState(EnemyOneId, OtherHandId, EPartState::Severed));
	TestTrue(TEXT("P14 첫 적 차례"), SharedRuntime->BeginCurrentActivation(ActiveId, RoundNumber));
	FAIActionDecision EnemyOneDecision;
	TestTrue(TEXT("P14 첫 적 모방"), SharedRuntime->RunEnemyActivation(EnemyOneId, RoundNumber, EnemyOneDecision));
	TestTrue(TEXT("P14 둘째 적 차례"), SharedRuntime->BeginCurrentActivation(ActiveId, RoundNumber));
	FAIActionDecision EnemyTwoDecision;
	TestTrue(TEXT("P14 둘째 적 모방"), SharedRuntime->RunEnemyActivation(EnemyTwoId, RoundNumber, EnemyTwoDecision));
	TestEqual(TEXT("P14 첫 적 Decision ID"), EnemyOneDecision.UnitInstanceId, EnemyOneId);
	TestEqual(TEXT("P14 둘째 적 Decision ID"), EnemyTwoDecision.UnitInstanceId, EnemyTwoId);
	TestEqual(TEXT("P14 첫 적 기록 Roll"), EnemyOneDecision.MimicRecordRoll, 0);
	TestEqual(TEXT("P14 둘째 적 기록 Roll"), EnemyTwoDecision.MimicRecordRoll, 1);
	TestNotEqual(TEXT("P14 실제 다른 기록 선택"), EnemyOneDecision.MimickedDefinition.Get(),
		EnemyTwoDecision.MimickedDefinition.Get());
	TestTrue(TEXT("P14 반복 기록이 모방 Weight를 늘리지 않음"),
		EnemyOneDecision.ActionRoll >= 1 && EnemyOneDecision.ActionRoll <= 20
		&& EnemyTwoDecision.ActionRoll >= 1 && EnemyTwoDecision.ActionRoll <= 20);
	TestEqual(TEXT("P14 적 실행은 공용 기록을 쓰지 않음"), SharedRuntime->GetRecordedPlayerAttacks().Num(), 2);
	TestTrue(TEXT("P14 첫 적 상태 조회"), SharedRuntime->GetUnitRuntime(EnemyOneId, UnitView));
	const FPartRuntime* EnemyOneArm = UnitView.FindPart(OtherHandId);
	TestTrue(TEXT("P14 첫 적 팔만 절단"), EnemyOneArm && EnemyOneArm->State == EPartState::Severed);
	TestTrue(TEXT("P14 둘째 적 상태 조회"), SharedRuntime->GetUnitRuntime(EnemyTwoId, UnitView));
	const FPartRuntime* EnemyTwoArm = UnitView.FindPart(OtherHandId);
	TestTrue(TEXT("P14 둘째 적 팔은 정상"), EnemyTwoArm && EnemyTwoArm->State == EPartState::Normal);

	// 사망 유닛, 절단 부위, 보호된 Single 기점을 제외하고 Horizontal 보호 기점은 허용한다.
	UUnitDefinition* Recorder = MakeUnit(HandId, 100, 100, 300.0f);
	UUnitDefinition* ValidTarget = MakeUnit(RootId, 100, 100, 200.0f);
	ValidTarget->Parts.Add(MakePart(ChildId, 100));
	ValidTarget->Parts.Add(MakePart(GrandchildId, 100));
	ValidTarget->Parts[0].bProtectedByDefault = true;
	UUnitDefinition* DeadTarget = MakeUnit(HandId, 100, 100, 0.0f);
	Enemy = MakeUnit(RootId, 100, 100, 100.0f);
	Enemy->bUsesActionPoints = false;
	Enemy->MaxActionPoints = 0;
	Enemy->InitialActionPoints = 0;
	MimicSkill = MakeSkill(RootId, EAttackType::Slash, 0.0f);
	MimicAction.Skill = MimicSkill;
	Enemy->AIActionOptions.Add(MimicAction);
	UBattleRuntime* TargetRuntime = NewObject<UBattleRuntime>();
	UPartyEquipmentState* TargetPartyState = NewObject<UPartyEquipmentState>(TargetRuntime);
	TArray<FBattleParticipantInput> P14TargetAllies;
	for (UUnitDefinition* Definition : {Recorder, ValidTarget, DeadTarget})
	{
		FBattleParticipantInput TargetInput;
		TargetInput.Definition = Definition;
		TargetInput.PartyEquipmentState = TargetPartyState;
		TargetInput.CharacterId = FGuid::NewGuid();
		TestTrue(TEXT("P14 대상 필터 아군 등록"),
			TargetPartyState->RegisterCharacter(TargetInput.CharacterId, Definition));
		TestTrue(TEXT("P14 대상 필터 아군 무기"),
			EquipTestWeapon(TargetPartyState, TargetInput.CharacterId, Definition));
		P14TargetAllies.Add(TargetInput);
	}
	P14EnemyInput.Definition = Enemy;
	if (!TestTrue(TEXT("P14 대상 필터 전투"), TargetRuntime->StartBattle(P14TargetAllies, {P14EnemyInput}, 22)))
	{
		return false;
	}
	const FGuid RecorderId = TargetRuntime->GetAllies()[0].UnitInstanceId;
	const FGuid ValidTargetId = TargetRuntime->GetAllies()[1].UnitInstanceId;
	const FGuid DeadTargetId = TargetRuntime->GetAllies()[2].UnitInstanceId;
	EnemyId = TargetRuntime->GetEnemies()[0].UnitInstanceId;
	USkillDefinition* HorizontalRecord = MakeSkill(HandId, EAttackType::Slash, 0.0f);
	HorizontalRecord->TargetMode = ESkillTargetMode::Horizontal;
	HorizontalRecord->bEndsActivation = true;
	TestTrue(TEXT("P14 대상 필터 기록자 차례"), TargetRuntime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestTrue(TEXT("P14 Horizontal 기록"), Execute(TargetRuntime, HorizontalRecord, RecorderId, RoundNumber,
		EnemyId, RootId, P14PlayerResult));
	TestTrue(TEXT("P14 기록자 유일 부위 절단"), TargetRuntime->SetPartState(RecorderId, HandId, EPartState::Severed));
	TestTrue(TEXT("P14 사망 대상 준비"), TargetRuntime->ChangeTotalHP(DeadTargetId, -100));
	TestTrue(TEXT("P14 유효 대상 절단 부위 준비"), TargetRuntime->SetPartState(ValidTargetId, GrandchildId, EPartState::Severed));
	TestTrue(TEXT("P14 유효 아군 차례"), TargetRuntime->BeginCurrentActivation(ActiveId, RoundNumber));
	P14EndRequest.UnitInstanceId = ValidTargetId;
	P14EndRequest.ExpectedRoundNumber = RoundNumber;
	TestTrue(TEXT("P14 유효 아군 차례 종료"), TargetRuntime->ExecuteBasicAction(P14EndRequest, P14EndResult));
	TestTrue(TEXT("P14 대상 필터 적 차례"), TargetRuntime->BeginCurrentActivation(ActiveId, RoundNumber));
	TestTrue(TEXT("P14 대상 필터 모방"), TargetRuntime->RunEnemyActivation(EnemyId, RoundNumber, P14Decision));
	TestEqual(TEXT("P14 사망·절단 대상 제외"), P14Decision.TargetUnitInstanceId, ValidTargetId);
	TestEqual(TEXT("P14 Horizontal 보호 기점 허용"), P14Decision.TargetPartId, RootId);
	TestNotEqual(TEXT("P14 절단 부위 제외"), P14Decision.TargetPartId, GrandchildId);

	// 45/35/20 구간은 정의 순서대로 선택한다.
	Ally = MakeUnit(HandId, 100, 100, 0.0f);
	Enemy = MakeUnit(RootId, 100, 100, 100.0f);
	Enemy->bUsesActionPoints = false;
	Enemy->MaxActionPoints = 0;
	Enemy->InitialActionPoints = 0;
	USkillDefinition* WeightSkills[3] = {
		MakeSkill(RootId, EAttackType::Slash, 0.0f),
		MakeSkill(RootId, EAttackType::Slash, 0.0f),
		MakeSkill(RootId, EAttackType::Slash, 0.0f)};
	const int32 Weights[3] = {45, 35, 20};
	const int32 WeightSeeds[3] = {1, 6, 8};
	const int32 ExpectedRolls[3] = {7, 62, 84};
	for (int32 ActionIndex = 0; ActionIndex < 3; ++ActionIndex)
	{
		FAIActionDefinition Action;
		Action.Skill = WeightSkills[ActionIndex];
		Action.Weight = Weights[ActionIndex];
		Enemy->AIActionOptions.Add(Action);
	}
	for (int32 ExpectedIndex = 0; ExpectedIndex < 3; ++ExpectedIndex)
	{
		Runtime = StartRuntime(Ally, Enemy, WeightSeeds[ExpectedIndex], AllyId, EnemyId);
		if (!TestNotNull(TEXT("P14 Weight 구간 전투"), Runtime)
			|| !TestTrue(TEXT("P14 Weight 구간 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
		{
			return false;
		}
		TestTrue(TEXT("P14 Weight 구간 실행"), Runtime->RunEnemyActivation(EnemyId, RoundNumber, P14Decision));
		TestEqual(TEXT("P14 Weight Roll 계약"), P14Decision.ActionRoll, ExpectedRolls[ExpectedIndex]);
		TestEqual(TEXT("P14 Weight 구간 선택"), P14Decision.Skill.Get(), WeightSkills[ExpectedIndex]);
	}

	// 기본 0, 음수, 명시 Override 0은 모두 제외되어 Wait한다.
	Enemy->AIActionOptions.Reset();
	for (const int32 Weight : {0, -5})
	{
		FAIActionDefinition Action;
		Action.Skill = WeightSkills[0];
		Action.Weight = Weight;
		Enemy->AIActionOptions.Add(Action);
	}
	FAIActionDefinition OverrideZeroAction;
	OverrideZeroAction.Skill = WeightSkills[0];
	OverrideZeroAction.Weight = 45;
	OverrideZeroAction.RemainingUsagePartCountWeights.Add(1, 0);
	Enemy->AIActionOptions.Add(OverrideZeroAction);
	TestTrue(TEXT("P14 모두 비활성 정의 허용"), Enemy->ValidateDefinition(P14Error));
	Runtime = StartRuntime(Ally, Enemy, 51, AllyId, EnemyId);
	if (!TestNotNull(TEXT("P14 모두 비활성 전투"), Runtime)
		|| !TestTrue(TEXT("P14 모두 비활성 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	TestTrue(TEXT("P14 모두 비활성 Wait"), Runtime->RunEnemyActivation(EnemyId, RoundNumber, P14Decision));
	TestTrue(TEXT("P14 명시 Override 0 후보 제외"), P14Decision.bWaited);

	// 실현 가능한 Weight 합이 int32를 넘으면 난수 없이 현재 차례를 끝낸다.
	Enemy->AIActionOptions.Reset();
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAIActionDefinition Action;
		Action.Skill = WeightSkills[Index];
		Action.Weight = MAX_int32;
		Enemy->AIActionOptions.Add(Action);
	}
	Runtime = StartRuntime(Ally, Enemy, 53, AllyId, EnemyId);
	if (!TestNotNull(TEXT("P14 Weight overflow 전투"), Runtime)
		|| !TestTrue(TEXT("P14 Weight overflow 차례"), Runtime->BeginCurrentActivation(ActiveId, RoundNumber)))
	{
		return false;
	}
	TestFalse(TEXT("P14 Weight overflow 거절"), Runtime->RunEnemyActivation(EnemyId, RoundNumber, P14Decision));
	TestTrue(TEXT("P14 Weight overflow 차례 종료"), P14Decision.BasicActionResult.bActivationEnded);
	TestFalse(TEXT("P14 Weight overflow 반복 행동 방지"), Runtime->CanUnitAct(EnemyId));

	// P17: 양팔 상태 16조합을 봉·칼에 각각 적용한다. 전투 Snapshot 연결은 P18이다.
	for (const bool bSword : {false, true})
	{
		const FName RightId(bSword ? TEXT("m_arm_right") : TEXT("d_arm_right"));
		const FName LeftId(bSword ? TEXT("m_arm_left") : TEXT("d_arm_left"));
		UUnitDefinition* OperationUnit = MakeUnit(RightId, 100, 200, 1.0f);
		OperationUnit->Parts.Add(MakePart(LeftId, 100));
		FBattleUnitRuntime Operator;
		Operator.Definition = OperationUnit;
		for (const FName Id : {RightId, LeftId})
		{
			FPartRuntime& Part = Operator.Parts.AddDefaulted_GetRef();
			Part.PartId = Id;
			Part.CurrentHP = 100;
		}
		FWeaponOperationProfile Profile;
		Profile.PrimaryPartIds = {RightId};
		Profile.bAlternativeAllowed = !bSword;
		Profile.AlternativePartIds = {LeftId};
		Profile.AlternativeDamageMultiplier = 0.6f;
		Profile.AlternativeAccuracyModifier = -15.0f;
		if (bSword)
		{
			Profile.PrimaryPartIds.Add(LeftId);
			Profile.NormalRequiredPartCount = 2;
			Profile.MinimumDamageMultiplier = 0.6f;
			Profile.MinimumAccuracyModifier = -10.0f;
			Profile.AlternativePartIds = {TEXT("d_arm_left")}; // 비활성 잔여 ID는 무시한다.
		}
		FWeaponOperationResult Operation;
		FString OperationError;
		for (int32 RightState = 0; RightState < 4; ++RightState)
		{
			for (int32 LeftState = 0; LeftState < 4; ++LeftState)
			{
				Operator.Parts[0].State = static_cast<EPartState>(RightState);
				Operator.Parts[1].State = static_cast<EPartState>(LeftState);
				const FString Case = FString::Printf(TEXT("P17 %s 오른팔%d 왼팔%d"), bSword ? TEXT("칼") : TEXT("봉"), RightState, LeftState);
				if (!TestTrue(Case, FWeaponOperationResolver::Resolve(Profile, Operator, Operation, OperationError)))
				{
					return false;
				}
				const bool bRight = RightState != 3;
				const bool bLeft = LeftState != 3;
				const EWeaponOperationState Expected = bSword
					? (bRight && bLeft ? EWeaponOperationState::Normal : (bRight || bLeft ? EWeaponOperationState::Minimum : EWeaponOperationState::Unavailable))
					: (bRight ? EWeaponOperationState::Normal : (bLeft ? EWeaponOperationState::Alternative : EWeaponOperationState::Unavailable));
				TestEqual(Case + TEXT(" 운용 상태"), static_cast<uint8>(Operation.State), static_cast<uint8>(Expected));
				TArray<FName> ExpectedParts;
				if (bRight) ExpectedParts.Add(RightId);
				if (bLeft && (bSword || !bRight)) ExpectedParts.Add(LeftId);
				TestTrue(Case + TEXT(" 선택 부위·순서"), Operation.PartIds == ExpectedParts);
				const bool bReduced = Expected == EWeaponOperationState::Minimum || Expected == EWeaponOperationState::Alternative;
				TestTrue(Case + TEXT(" 피해 보정"), FMath::IsNearlyEqual(Operation.DamageMultiplier, bReduced ? 0.6 : 1.0, 0.000001));
				TestEqual(Case + TEXT(" 명중 보정"), Operation.AccuracyModifier, bReduced ? (bSword ? -10.0f : -15.0f) : 0.0f);
				TestTrue(Case + TEXT(" 원본 유지"), Operator.Parts[0].State == static_cast<EPartState>(RightState)
					&& Operator.Parts[1].State == static_cast<EPartState>(LeftState)
					&& Operator.Parts[0].CurrentHP == 100 && Profile.PrimaryPartIds[0] == RightId && OperationError.IsEmpty());
			}
		}

		USkillDefinition* OperationSkill = MakeSkill(RightId, EAttackType::Blunt, 100.0f);
		Operator.Parts[0].State = EPartState::Severed;
		Operator.Parts[1].State = EPartState::Damaged;
		TestTrue(TEXT("P17 축소·대체 계산"), FWeaponOperationResolver::Resolve(Profile, Operator, Operation, OperationError));
		FBodyStateModifierResult Body;
		TestTrue(TEXT("P17 기존 고정 오른팔 대신 선택 왼팔"), CalculateBodyStateModifiers(Operator, *OperationSkill, Operation.PartIds, Body));
		TestEqual(TEXT("P17 왼팔 손상 보정"), Body.DamageMultiplier, 0.5);
		TestEqual(TEXT("P17 손상 명중"), Body.AccuracyModifier, -20.0f);
		TestEqual(TEXT("P17 보정 원인 왼팔"), Body.SourcePartId, LeftId);
		FDirectDamageInput DamageInput;
		DamageInput.SkillDamage = 100.0;
		DamageInput.WeaponOperationModifier = Operation.DamageMultiplier;
		DamageInput.BodyStateModifier = Body.DamageMultiplier;
		FDirectDamageResult DamageResult;
		TestTrue(TEXT("P17 기존 P09 계산"), FBattleDamageCalculator::CalculateDirectDamage(DamageInput, DamageResult));
		TestTrue(TEXT("P17 운용 단계 60"), FMath::IsNearlyEqual(DamageResult.AfterWeaponOperationModifier, 60.0, 0.00001));
		TestEqual(TEXT("P17 운용·손상 한 번씩 적용 30"), DamageResult.FinalDamage, 30);
		Operator.Parts[1].Fracture.RemainingActivations = 2;
		TestTrue(TEXT("P17 선택 팔 골절"), CalculateBodyStateModifiers(Operator, *OperationSkill, Operation.PartIds, Body));
		DamageInput.EquipmentModifier = 2.0;
		DamageInput.BodyStateModifier = Body.DamageMultiplier;
		TestTrue(TEXT("P17 장비·운용·몸 상태·골절 결합"), FBattleDamageCalculator::CalculateDirectDamage(DamageInput, DamageResult));
		TestEqual(TEXT("P17 장비 단계 200"), DamageResult.AfterEquipmentModifier, 200.0);
		TestEqual(TEXT("P17 골절 포함 최종 54"), DamageResult.FinalDamage, 54);
		TestEqual(TEXT("P17 운용과 몸 상태 명중 별도 합산"), Operation.AccuracyModifier + Body.AccuracyModifier, bSword ? -35.0f : -40.0f);

		Operator.Parts[0].State = EPartState::Normal;
		TestTrue(TEXT("P17 양팔 재계산"), FWeaponOperationResolver::Resolve(Profile, Operator, Operation, OperationError));
		TestTrue(TEXT("P17 선택 부위만 몸 상태에 반영"), CalculateBodyStateModifiers(Operator, *OperationSkill, Operation.PartIds, Body));
		TestTrue(TEXT("P17 봉 반대팔 손상·골절 무시 / 칼 최악 상태 한 번"), FMath::IsNearlyEqual(Body.DamageMultiplier, bSword ? 0.45 : 1.0));
		Operator.Parts[0].Fracture.RemainingActivations = 2;
		TestTrue(TEXT("P17 양팔 골절 보정"), CalculateBodyStateModifiers(Operator, *OperationSkill, Operation.PartIds, Body));
		TestTrue(TEXT("P17 복수 골절도 한 번"), FMath::IsNearlyEqual(Body.DamageMultiplier, bSword ? 0.45 : 0.9));
		Operator.Parts[0].State = EPartState::Disabled;
		Operator.Parts[0].Fracture.RemainingActivations = 0;
		Operator.Parts[1].State = EPartState::Severed;
		TestTrue(TEXT("P17 무력화 운용"), FWeaponOperationResolver::Resolve(Profile, Operator, Operation, OperationError));
		TestTrue(TEXT("P17 무력화 보정"), CalculateBodyStateModifiers(Operator, *OperationSkill, Operation.PartIds, Body));
		TestEqual(TEXT("P17 기본 무력화"), Body.DamageMultiplier, 0.75);
		OperationSkill->bOverrideBodyStatePenalties = true;
		OperationSkill->DisabledPenalty = {0.8f, -8.0f};
		TestTrue(TEXT("P17 기존 스킬 재정의 사용"), CalculateBodyStateModifiers(Operator, *OperationSkill, Operation.PartIds, Body));
		TestTrue(TEXT("P17 무력화 재정의"), FMath::IsNearlyEqual(Body.DamageMultiplier, 0.8, 0.000001));
		TestEqual(TEXT("P17 타격 정책 미적용"), Body.HitCount, 1);

		FWeaponOperationProfile InvalidProfile = Profile;
		InvalidProfile.PrimaryPartIds.Add(RightId);
		TestFalse(TEXT("P17 중복 Profile 거절"), FWeaponOperationResolver::Resolve(InvalidProfile, Operator, Operation, OperationError));
		TestTrue(TEXT("P17 실패 출력 초기화"), Operation.State == EWeaponOperationState::Unavailable && Operation.PartIds.IsEmpty() && !OperationError.IsEmpty());
		InvalidProfile = Profile;
		InvalidProfile.PrimaryPartIds[0] = TEXT("UnknownPart");
		TestFalse(TEXT("P17 없는 ID를 절단으로 숨기지 않음"), FWeaponOperationResolver::Resolve(InvalidProfile, Operator, Operation, OperationError));
		Operator.Parts.RemoveAt(0);
		TestFalse(TEXT("P17 Runtime 부위 누락"), FWeaponOperationResolver::Resolve(Profile, Operator, Operation, OperationError));
		TestFalse(TEXT("P17 몸 상태 부위 누락"), CalculateBodyStateModifiers(Operator, *OperationSkill, Profile.PrimaryPartIds, Body));
		TestTrue(TEXT("P17 몸 상태 실패 출력 초기화"), Body.SourcePartId.IsNone() && Body.RemainingPartCount == 0);
	}

	// P18: P16 장착 상태를 값 Snapshot으로 복사하고 실제 맨손·방어·기록 흐름에 연결한다.
	{
		const FName RightArmId(TEXT("p18_arm_right"));
		const FName LeftArmId(TEXT("p18_arm_left"));
		const FName TargetId(TEXT("p18_body"));
		UUnitDefinition* P18Ally = MakeUnit(RightArmId, 100, 100, 0.0f);
		P18Ally->Parts.Add(MakePart(LeftArmId, 100));
		P18Ally->Accuracy = 150.0f;
		P18Ally->InitialActionPoints = 0;
		P18Ally->EquipmentSlotPartIds = {
			{EEquipmentSlot::RightArm, RightArmId}, {EEquipmentSlot::LeftArm, LeftArmId}};
		UUnitDefinition* P18Enemy = MakeUnit(TargetId, 1000, 1000, 100.0f);
		P18Enemy->Defense = 1000.0f;
		P18Enemy->AttackTypeMultipliers[EAttackType::Blunt] = 10.0f;
		P18Enemy->Guard.PartId = TargetId;
		P18Enemy->Guard.BaseDamageReduction = 0.9f;

		UPartyEquipmentState* P18Party = NewObject<UPartyEquipmentState>();
		const FGuid P18CharacterId = FGuid::NewGuid();
		TestTrue(TEXT("P18 맨손 캐릭터 등록"), P18Party->RegisterCharacter(P18CharacterId, P18Ally));
		FBattleParticipantInput P18AllyInput;
		P18AllyInput.Definition = P18Ally;
		P18AllyInput.PartyEquipmentState = P18Party;
		P18AllyInput.CharacterId = P18CharacterId;
		FBattleParticipantInput P18EnemyInput;
		P18EnemyInput.Definition = P18Enemy;
		UBattleRuntime* P18Runtime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 맨손 전투 진입"), P18Runtime->StartBattle({P18AllyInput}, {P18EnemyInput}, 73));
		TestTrue(TEXT("P18 왼팔 손상"), P18Runtime->SetPartState(P18CharacterId, LeftArmId, EPartState::Damaged));
		FGuid P18ActiveId;
		int32 P18Round = 0;
		TestTrue(TEXT("P18 적 차례 시작"), P18Runtime->BeginCurrentActivation(P18ActiveId, P18Round));
		TestEqual(TEXT("P18 방어 준비 적 차례"), P18ActiveId, P18Runtime->GetEnemies()[0].UnitInstanceId);
		USkillDefinition* P18Fracture = MakeSkill(TargetId, EAttackType::Blunt, 0.0f);
		P18Fracture->FractureChance = 1.0f;
		P18Fracture->bEndsActivation = false;
		FSkillExecutionResult P18FractureResult;
		TestTrue(TEXT("P18 왼팔 골절 적용"), Execute(P18Runtime, P18Fracture, P18ActiveId, P18Round,
			P18CharacterId, LeftArmId, P18FractureResult));
		FBattleActionRequest P18GuardRequest;
		P18GuardRequest.UnitInstanceId = P18ActiveId;
		P18GuardRequest.ExpectedRoundNumber = P18Round;
		P18GuardRequest.Type = EBattleActionType::Guard;
		FActionCommitResult P18GuardResult;
		TestTrue(TEXT("P18 높은 Guard 준비"), P18Runtime->ExecuteBasicAction(P18GuardRequest, P18GuardResult));
		TestTrue(TEXT("P18 아군 차례 시작"), P18Runtime->BeginCurrentActivation(P18ActiveId, P18Round));
		TestEqual(TEXT("P18 아군 CharacterId 런타임 ID"), P18ActiveId, P18CharacterId);
		FBattleUnitRuntime P18View;
		TestTrue(TEXT("P18 왼팔 조회"), P18Runtime->GetUnitRuntime(P18CharacterId, P18View));
		TestEqual(TEXT("P18 왼팔 골절 확인"), P18View.FindPart(LeftArmId)->Fracture.RemainingActivations, 2);
		USkillDefinition* P18Basic = MakeSkill(RightArmId, EAttackType::Slash, 18.0f, true);
		P18Basic->ActionType = EBattleActionType::BasicAttack;
		P18Basic->ActionPointCost = 0;
		P18Basic->HitChanceModifier = 3.0f;
		P18Basic->FractureChance = 0.1f;
		P18Basic->BleedingChance = 0.15f;
		FSkillExecutionResult P18Attack;
		TestTrue(TEXT("P18 맨손 기본공격"), Execute(P18Runtime, P18Basic, P18CharacterId, P18Round,
			P18Runtime->GetEnemies()[0].UnitInstanceId, TargetId, P18Attack));
		TestEqual(TEXT("P18 양팔 두 타격"), P18Attack.DirectResults.Num(), 2);
		if (P18Attack.DirectResults.Num() == 2)
		{
			TestEqual(TEXT("P18 오른팔 HitIndex"), P18Attack.DirectResults[0].HitIndex, 0);
			TestEqual(TEXT("P18 왼팔 HitIndex"), P18Attack.DirectResults[1].HitIndex, 1);
			TestEqual(TEXT("P18 오른팔 정상 명중"), P18Attack.DirectResults[0].HitCheckResult.HitChance, 95.0f);
			TestEqual(TEXT("P18 왼팔 손상+골절 명중"), P18Attack.DirectResults[1].HitCheckResult.HitChance, 75.0f);
			int32 P18HitCount = 0;
			for (const FSkillDirectTargetResult& Direct : P18Attack.DirectResults)
			{
				if (Direct.Outcome == ESkillTargetOutcome::Hit)
				{
					++P18HitCount;
					TestEqual(TEXT("P18 방어·타입·Guard 무시 최종1"), Direct.DirectDamageResult.FinalDamage, 1);
					TestEqual(TEXT("P18 P09 방어 뒤1"), Direct.DirectDamageResult.AfterDefense, 1.0);
					TestEqual(TEXT("P18 P09 타입 뒤1"), Direct.DirectDamageResult.AfterAttackTypeMultiplier, 1.0);
					TestEqual(TEXT("P18 P09 Guard 뒤1"), Direct.DirectDamageResult.AfterGuardReduction, 1.0);
				}
			}
			TestTrue(TEXT("P18 피해1 실제 적중 존재"), P18HitCount > 0);
		}
		TestEqual(TEXT("P18 기본공격 AP 행동당 +2"), P18Attack.CommitResult.ActionPointDelta, 2);
		const TArray<FRecordedPlayerAttack>& P18Records = P18Runtime->GetRecordedPlayerAttacks();
		TestEqual(TEXT("P18 실제 Context 한 건 기록"), P18Records.Num(), 1);
		if (P18Records.Num() == 1)
		{
			TestEqual(TEXT("P18 기록 Blunt"), P18Records[0].AttackType, EAttackType::Blunt);
			TestEqual(TEXT("P18 기록 Single"), P18Records[0].TargetMode, ESkillTargetMode::Single);
			TestEqual(TEXT("P18 기록 피해1"), P18Records[0].BaseDamage, 1.0f);
			TestEqual(TEXT("P18 기록 골절1%"), P18Records[0].FractureChance, 0.01f);
			TestEqual(TEXT("P18 기록 출혈0"), P18Records[0].BleedingChance, 0.0f);
			TestEqual(TEXT("P18 기록 2타"), P18Records[0].HitCount, 2);
		}
		const int32 EnemyHPAfterAttack = P18Runtime->GetEnemies()[0].CurrentTotalHP;
		FSkillExecutionResult RejectedAttack;
		TestFalse(TEXT("P18 차례당 재공격 거절"), Execute(P18Runtime, P18Basic, P18CharacterId, P18Round,
			P18Runtime->GetEnemies()[0].UnitInstanceId, TargetId, RejectedAttack));
		TestEqual(TEXT("P18 재공격 HP 불변"), P18Runtime->GetEnemies()[0].CurrentTotalHP, EnemyHPAfterAttack);
		TestTrue(TEXT("P18 재공격 AP 조회"), P18Runtime->GetUnitRuntime(P18CharacterId, P18View));
		TestEqual(TEXT("P18 재공격 AP 불변"), P18View.CurrentActionPoints, 2);

		USkillDefinition* P18Skill = MakeSkill(RightArmId, EAttackType::Blunt, 10.0f);
		P18Skill->ActionPointCost = 0;
		UBattleRuntime* SkillRejectRuntime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 맨손 Skill 거절 전투"), SkillRejectRuntime->StartBattle({P18AllyInput}, {P18EnemyInput}, 74));
		TestTrue(TEXT("P18 맨손 Skill 거절 적 차례"), SkillRejectRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		FBattleActionRequest EndEnemy;
		EndEnemy.UnitInstanceId = P18ActiveId;
		EndEnemy.ExpectedRoundNumber = P18Round;
		EndEnemy.Type = EBattleActionType::EndActivation;
		TestTrue(TEXT("P18 맨손 Skill 거절 적 종료"), SkillRejectRuntime->ExecuteBasicAction(EndEnemy, P18GuardResult));
		TestTrue(TEXT("P18 맨손 Skill 거절 아군 차례"), SkillRejectRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		FSkillExecutionResult SkillRejected;
		TestFalse(TEXT("P18 맨손은 일반 Skill 불가"), Execute(SkillRejectRuntime, P18Skill, P18CharacterId,
			P18Round, SkillRejectRuntime->GetEnemies()[0].UnitInstanceId, TargetId, SkillRejected));
		TestEqual(TEXT("P18 맨손 Skill 실패"), SkillRejected.Failure, ESkillExecutionFailure::UsagePartsUnavailable);

		TestTrue(TEXT("P18 한 팔 절단 준비"), SkillRejectRuntime->SetPartState(P18CharacterId, RightArmId, EPartState::Severed));
		P18Basic->ActionType = EBattleActionType::BasicAttack;
		FSkillExecutionResult OneArmAttack;
		TestTrue(TEXT("P18 한 팔 기본공격"), Execute(SkillRejectRuntime, P18Basic, P18CharacterId, P18Round,
			SkillRejectRuntime->GetEnemies()[0].UnitInstanceId, TargetId, OneArmAttack));
		TestEqual(TEXT("P18 한 팔 한 타격"), OneArmAttack.DirectResults.Num(), 1);

		UBattleRuntime* NoArmRuntime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 양팔 절단 전투"), NoArmRuntime->StartBattle({P18AllyInput}, {P18EnemyInput}, 75));
		TestTrue(TEXT("P18 양팔 절단 적 차례"), NoArmRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		EndEnemy.UnitInstanceId = P18ActiveId;
		EndEnemy.ExpectedRoundNumber = P18Round;
		TestTrue(TEXT("P18 양팔 절단 적 종료"), NoArmRuntime->ExecuteBasicAction(EndEnemy, P18GuardResult));
		TestTrue(TEXT("P18 양팔 절단 아군 차례"), NoArmRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		TestTrue(TEXT("P18 오른팔 절단"), NoArmRuntime->SetPartState(P18CharacterId, RightArmId, EPartState::Severed));
		TestTrue(TEXT("P18 왼팔 절단"), NoArmRuntime->SetPartState(P18CharacterId, LeftArmId, EPartState::Severed));
		FSkillExecutionRequest NoArmRequest;
		NoArmRequest.Skill = P18Basic;
		NoArmRequest.UnitInstanceId = P18CharacterId;
		NoArmRequest.ExpectedRoundNumber = P18Round;
		NoArmRequest.TargetUnitInstanceId = NoArmRuntime->GetEnemies()[0].UnitInstanceId;
		NoArmRequest.TargetPartId = TargetId;
		TestEqual(TEXT("P18 양팔 절단 공격불가"), NoArmRuntime->CanExecuteSkill(NoArmRequest),
			ESkillExecutionFailure::UsagePartsUnavailable);

		UEquipmentDefinition* SnapshotWeapon = NewObject<UEquipmentDefinition>(P18Party);
		SnapshotWeapon->EquipmentId = TEXT("p18_snapshot_weapon");
		SnapshotWeapon->DisplayName = FText::FromString(TEXT("P18 Snapshot Weapon"));
		SnapshotWeapon->WeaponData.WeaponClassId = TEXT("p18_weapon");
		SnapshotWeapon->WeaponData.DamageMultiplier = 1.0f;
		SnapshotWeapon->WeaponData.OperationProfile.PrimaryPartIds = {RightArmId};
		P18Ally->AllowedWeaponClassIds.Add(TEXT("p18_weapon"));
		FEquipmentInstance SnapshotWeaponInstance;
		TestTrue(TEXT("P18 Snapshot 무기 추가"), P18Party->CreateAndAddEquipment(SnapshotWeapon, SnapshotWeaponInstance));
		TestTrue(TEXT("P18 Snapshot 무기 장착"), P18Party->TryEquip(P18CharacterId, EEquipmentSlot::MainHand,
			SnapshotWeaponInstance.EquipmentInstanceId).bSuccess);
		UEquipmentDefinition* SnapshotArmor = NewObject<UEquipmentDefinition>(P18Party);
		SnapshotArmor->EquipmentId = TEXT("p18_snapshot_armor");
		SnapshotArmor->DisplayName = FText::FromString(TEXT("P18 Snapshot Armor"));
		SnapshotArmor->EquipmentType = EEquipmentType::Armor;
		SnapshotArmor->EquipSlot = EEquipmentSlot::RightArm;
		SnapshotArmor->ArmorData.ArmorClassId = TEXT("p18_armor");
		SnapshotArmor->ArmorData.DefenseModifier = 5.0f;
		P18Ally->AllowedArmorClassIds.Add(TEXT("p18_armor"));
		FEquipmentInstance SnapshotArmorInstance;
		TestTrue(TEXT("P18 Snapshot 방어구 추가"), P18Party->CreateAndAddEquipment(SnapshotArmor, SnapshotArmorInstance));
		TestTrue(TEXT("P18 Snapshot 방어구 장착"), P18Party->TryEquip(P18CharacterId, EEquipmentSlot::RightArm,
			SnapshotArmorInstance.EquipmentInstanceId).bSuccess);
		UBattleRuntime* SnapshotRuntime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 장착 Snapshot 진입"), SnapshotRuntime->StartBattle({P18AllyInput}, {P18EnemyInput}, 76));
		TestTrue(TEXT("P18 장착 Snapshot 조회"), SnapshotRuntime->GetUnitRuntime(P18CharacterId, P18View));
		TestEqual(TEXT("P18 무기 값복사"), P18View.EquipmentSnapshot.WeaponDamageMultiplier, 1.0f);
		TestEqual(TEXT("P18 방어 값복사"), P18View.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(RightArmId), 5.0f);
		TestTrue(TEXT("P18 방어 실제 적 차례"), SnapshotRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		USkillDefinition* ArmorAttack = MakeSkill(TargetId, EAttackType::Blunt, 100.0f);
		FSkillExecutionResult ArmorAttackResult;
		TestTrue(TEXT("P18 방어구 실제 공격"), Execute(SnapshotRuntime, ArmorAttack, P18ActiveId, P18Round,
			P18CharacterId, RightArmId, ArmorAttackResult));
		TestEqual(TEXT("P18 피격 부위 방어구 +5 최종95"), ArmorAttackResult.DirectDamageResult.FinalDamage, 95);
		SnapshotWeapon->WeaponData.DamageMultiplier = 9.0f;
		SnapshotArmor->ArmorData.DefenseModifier = 99.0f;
		TestTrue(TEXT("P18 원본 변경 후 현재 조회"), SnapshotRuntime->GetUnitRuntime(P18CharacterId, P18View));
		TestEqual(TEXT("P18 현재 전투 무기 독립"), P18View.EquipmentSnapshot.WeaponDamageMultiplier, 1.0f);
		TestEqual(TEXT("P18 현재 전투 방어 독립"), P18View.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(RightArmId), 5.0f);
		UBattleRuntime* NextSnapshotRuntime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 다음 진입 갱신"), NextSnapshotRuntime->StartBattle({P18AllyInput}, {P18EnemyInput}, 77));
		TestTrue(TEXT("P18 다음 Snapshot 조회"), NextSnapshotRuntime->GetUnitRuntime(P18CharacterId, P18View));
		TestEqual(TEXT("P18 다음 무기값 반영"), P18View.EquipmentSnapshot.WeaponDamageMultiplier, 9.0f);
		TestEqual(TEXT("P18 다음 방어값 반영"), P18View.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(RightArmId), 99.0f);
		TestTrue(TEXT("P18 무기 실제 적 차례"), NextSnapshotRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		EndEnemy.UnitInstanceId = P18ActiveId;
		EndEnemy.ExpectedRoundNumber = P18Round;
		TestTrue(TEXT("P18 무기 실제 적 종료"), NextSnapshotRuntime->ExecuteBasicAction(EndEnemy, P18GuardResult));
		TestTrue(TEXT("P18 무기 실제 아군 차례"), NextSnapshotRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		TestTrue(TEXT("P18 무기 사용팔 손상"), NextSnapshotRuntime->SetPartState(P18CharacterId, RightArmId, EPartState::Damaged));
		USkillDefinition* WeaponSkill = MakeSkill(RightArmId, EAttackType::Slash, 10.0f, false);
		WeaponSkill->RequiredWeaponClassId = TEXT("p18_weapon");
		WeaponSkill->ActionPointCost = 0;
		FSkillExecutionResult WeaponAttackResult;
		TestTrue(TEXT("P18 장착 무기 실제 Skill"), Execute(NextSnapshotRuntime, WeaponSkill, P18CharacterId, P18Round,
			NextSnapshotRuntime->GetEnemies()[0].UnitInstanceId, TargetId, WeaponAttackResult));
		TestEqual(TEXT("P18 무기 명중+사용팔 몸상태"), WeaponAttackResult.HitCheckResult.HitChance, 80.0f);
		TestTrue(TEXT("P18 무기 실제 적중"), WeaponAttackResult.HitCheckResult.bHit);
		if (WeaponAttackResult.HitCheckResult.bHit)
		{
			TestEqual(TEXT("P18 장비 배율 단계90"), WeaponAttackResult.DirectDamageResult.AfterEquipmentModifier, 90.0);
			TestEqual(TEXT("P18 P17 운용 단계90"), WeaponAttackResult.DirectDamageResult.AfterWeaponOperationModifier, 90.0);
			TestEqual(TEXT("P18 P12 몸상태 단계45"), WeaponAttackResult.DirectDamageResult.AfterBodyStateModifier, 45.0);
		}

		UUnitDefinition* MimicEnemy = DuplicateObject(P18Enemy, GetTransientPackage());
		MimicEnemy->Speed = 0.0f;
		MimicEnemy->Accuracy = 150.0f;
		MimicEnemy->bUsesActionPoints = false;
		MimicEnemy->MaxActionPoints = 0;
		MimicEnemy->InitialActionPoints = 0;
		USkillDefinition* MimicDefinition = MakeSkill(TargetId, EAttackType::Slash, 999.0f);
		FAIActionDefinition P18MimicAction;
		P18MimicAction.Source = EAIActionSource::Mimic;
		P18MimicAction.Skill = MimicDefinition;
		P18MimicAction.Weight = 1;
		MimicEnemy->AIActionOptions = {P18MimicAction};
		P18Ally->Speed = 100.0f;
		FBattleParticipantInput MimicEnemyInput;
		MimicEnemyInput.Definition = MimicEnemy;
		UPartyEquipmentState* MimicParty = NewObject<UPartyEquipmentState>();
		const FGuid MimicCharacterId = FGuid::NewGuid();
		TestTrue(TEXT("P18 모방 맨손 캐릭터 등록"), MimicParty->RegisterCharacter(MimicCharacterId, P18Ally));
		FBattleParticipantInput MimicAllyInput;
		MimicAllyInput.Definition = P18Ally;
		MimicAllyInput.PartyEquipmentState = MimicParty;
		MimicAllyInput.CharacterId = MimicCharacterId;
		UBattleRuntime* MimicRuntime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 맨손 모방 전투"), MimicRuntime->StartBattle({MimicAllyInput}, {MimicEnemyInput}, 81));
		TestTrue(TEXT("P18 맨손 모방 아군 차례"), MimicRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		FSkillExecutionResult MimicSourceAttack;
		TestTrue(TEXT("P18 맨손 모방 원본 공격"), Execute(MimicRuntime, P18Basic, MimicCharacterId, P18Round,
			MimicRuntime->GetEnemies()[0].UnitInstanceId, TargetId, MimicSourceAttack));
		FBattleActionRequest MimicEnd;
		MimicEnd.UnitInstanceId = MimicCharacterId;
		MimicEnd.ExpectedRoundNumber = P18Round;
		MimicEnd.Type = EBattleActionType::EndActivation;
		TestTrue(TEXT("P18 맨손 모방 아군 종료"), MimicRuntime->ExecuteBasicAction(MimicEnd, P18GuardResult));
		TestTrue(TEXT("P18 맨손 모방 적 차례"), MimicRuntime->BeginCurrentActivation(P18ActiveId, P18Round));
		FAIActionDecision P18MimicDecision;
		TestTrue(TEXT("P18 맨손 실제 모방"), MimicRuntime->RunEnemyActivation(P18ActiveId, P18Round, P18MimicDecision));
		TestEqual(TEXT("P18 모방 Blunt"), P18MimicDecision.SkillResult.DirectDamageResult.AttackType, EAttackType::Blunt);
		TestEqual(TEXT("P18 모방 기록 2타"), P18MimicDecision.SkillResult.DirectResults.Num(), 2);
		if (!P18MimicDecision.SkillResult.DirectResults.IsEmpty())
		{
			TestTrue(TEXT("P18 모방 기존 0.8"), FMath::IsNearlyEqual(
				P18MimicDecision.SkillResult.DirectResults[0].DirectDamageResult.SkillDamage, 0.8, 0.00001));
		}

		const FGuid P18CharacterTwoId = FGuid::NewGuid();
		TestTrue(TEXT("P18 둘째 아군 등록"), P18Party->RegisterCharacter(P18CharacterTwoId, P18Ally));
		UEquipmentDefinition* WeaponTwo = DuplicateObject(SnapshotWeapon, P18Party);
		WeaponTwo->EquipmentId = TEXT("p18_snapshot_weapon_two");
		WeaponTwo->WeaponData.DamageMultiplier = 2.0f;
		FEquipmentInstance WeaponTwoInstance;
		TestTrue(TEXT("P18 둘째 무기 추가"), P18Party->CreateAndAddEquipment(WeaponTwo, WeaponTwoInstance));
		TestTrue(TEXT("P18 둘째 무기 장착"), P18Party->TryEquip(P18CharacterTwoId, EEquipmentSlot::MainHand,
			WeaponTwoInstance.EquipmentInstanceId).bSuccess);
		UEquipmentDefinition* ArmorTwo = DuplicateObject(SnapshotArmor, P18Party);
		ArmorTwo->EquipmentId = TEXT("p18_snapshot_armor_two");
		ArmorTwo->ArmorData.DefenseModifier = 7.0f;
		FEquipmentInstance ArmorTwoInstance;
		TestTrue(TEXT("P18 둘째 방어구 추가"), P18Party->CreateAndAddEquipment(ArmorTwo, ArmorTwoInstance));
		TestTrue(TEXT("P18 둘째 방어구 장착"), P18Party->TryEquip(P18CharacterTwoId, EEquipmentSlot::RightArm,
			ArmorTwoInstance.EquipmentInstanceId).bSuccess);
		FBattleParticipantInput P18AllyTwoInput = P18AllyInput;
		P18AllyTwoInput.CharacterId = P18CharacterTwoId;
		UBattleRuntime* MultiSnapshotRuntime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 복수 아군 진입"), MultiSnapshotRuntime->StartBattle(
			{P18AllyInput, P18AllyTwoInput}, {P18EnemyInput}, 79));
		FBattleUnitRuntime FirstSnapshotView;
		FBattleUnitRuntime SecondSnapshotView;
		TestTrue(TEXT("P18 첫째 Snapshot 조회"), MultiSnapshotRuntime->GetUnitRuntime(P18CharacterId, FirstSnapshotView));
		TestTrue(TEXT("P18 둘째 Snapshot 조회"), MultiSnapshotRuntime->GetUnitRuntime(P18CharacterTwoId, SecondSnapshotView));
		TestEqual(TEXT("P18 첫째 독립 무기값"), FirstSnapshotView.EquipmentSnapshot.WeaponDamageMultiplier, 9.0f);
		TestEqual(TEXT("P18 둘째 독립 무기값"), SecondSnapshotView.EquipmentSnapshot.WeaponDamageMultiplier, 2.0f);
		TestEqual(TEXT("P18 첫째 독립 방어값"), FirstSnapshotView.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(RightArmId), 99.0f);
		TestEqual(TEXT("P18 둘째 독립 방어값"), SecondSnapshotView.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(RightArmId), 7.0f);
		TestTrue(TEXT("P18 첫째 무기 해제"), P18Party->TryUnequip(P18CharacterId, EEquipmentSlot::MainHand).bSuccess);
		TestTrue(TEXT("P18 첫째 방어구 해제"), P18Party->TryUnequip(P18CharacterId, EEquipmentSlot::RightArm).bSuccess);
		WeaponTwo->WeaponData.OperationProfile.PrimaryPartIds = {LeftArmId};
		TestTrue(TEXT("P18 장착 변경 후 현재 첫째 조회"), MultiSnapshotRuntime->GetUnitRuntime(P18CharacterId, FirstSnapshotView));
		TestTrue(TEXT("P18 Profile 변경 후 현재 둘째 조회"), MultiSnapshotRuntime->GetUnitRuntime(P18CharacterTwoId, SecondSnapshotView));
		TestTrue(TEXT("P18 현재 첫째 장착 유지"), FirstSnapshotView.EquipmentSnapshot.WeaponInstanceId.IsValid());
		TestEqual(TEXT("P18 현재 첫째 방어 유지"), FirstSnapshotView.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(RightArmId), 99.0f);
		TestEqual(TEXT("P18 현재 둘째 Profile 배열 독립"), SecondSnapshotView.EquipmentSnapshot.WeaponOperationProfile.PrimaryPartIds[0], RightArmId);
		UBattleRuntime* MultiNextRuntime = NewObject<UBattleRuntime>();
		TestTrue(TEXT("P18 복수 아군 다음 진입"), MultiNextRuntime->StartBattle(
			{P18AllyInput, P18AllyTwoInput}, {P18EnemyInput}, 80));
		TestTrue(TEXT("P18 다음 첫째 조회"), MultiNextRuntime->GetUnitRuntime(P18CharacterId, FirstSnapshotView));
		TestTrue(TEXT("P18 다음 둘째 조회"), MultiNextRuntime->GetUnitRuntime(P18CharacterTwoId, SecondSnapshotView));
		TestFalse(TEXT("P18 다음 첫째 무기 해제 반영"), FirstSnapshotView.EquipmentSnapshot.WeaponInstanceId.IsValid());
		TestEqual(TEXT("P18 다음 첫째 방어 해제 반영"), FirstSnapshotView.EquipmentSnapshot.ArmorDefenseModifiers.FindRef(RightArmId), 0.0f);
		TestEqual(TEXT("P18 다음 둘째 Profile 변경 반영"), SecondSnapshotView.EquipmentSnapshot.WeaponOperationProfile.PrimaryPartIds[0], LeftArmId);

		FBattleParticipantInput InvalidStageInput = P18AllyInput;
		InvalidStageInput.StageState.UnitInstanceId = FGuid::NewGuid();
		UBattleRuntime* InvalidRuntime = NewObject<UBattleRuntime>();
		TestFalse(TEXT("P18 Stage CharacterId 불일치 전체 취소"),
			InvalidRuntime->StartBattle({P18AllyInput, InvalidStageInput}, {P18EnemyInput}, 78));
		TestTrue(TEXT("P18 실패 Allies 초기화"), InvalidRuntime->GetAllies().IsEmpty());
		TestEqual(TEXT("P18 실패 Phase 초기화"), InvalidRuntime->GetBattlePhase(), EBattlePhase::NotStarted);

		FPartyInventory InvalidInventory;
		FCharacterEquipmentState InvalidCharacter;
		InvalidCharacter.CharacterId = P18CharacterId;
		InvalidCharacter.UnitDefinition = P18Ally;
		InvalidCharacter.EquippedInstanceIds.Add(EEquipmentSlot::MainHand, FGuid::NewGuid());
		FEquipmentSnapshot InvalidSnapshot;
		FString SnapshotError;
		TestFalse(TEXT("P18 없는 Instance GUID 거절"), FEquipmentSnapshotBuilder::Build(InvalidInventory,
			InvalidCharacter, *P18Ally, InvalidSnapshot, SnapshotError));
		TestTrue(TEXT("P18 Instance 오류 상세"), SnapshotError.Contains(TEXT("Slot 0")));
		TestFalse(TEXT("P18 실패 Snapshot 미설정"), InvalidSnapshot.bIsSet);
		UUnitDefinition* InvalidMapping = DuplicateObject(P18Ally, GetTransientPackage());
		InvalidMapping->EquipmentSlotPartIds.Add(EEquipmentSlot::LeftArm, RightArmId);
		FString DefinitionError;
		TestFalse(TEXT("P18 슬롯 Part 중복 거절"), InvalidMapping->ValidateDefinition(DefinitionError));
	}

	// 두 공격 타입 모두 Hit 직전 상태로 분산하며 Connected와 같은 수신 부위를 별도 정산한다.
	for (const EAttackType AttackType : {EAttackType::Blunt, EAttackType::Slash})
	{
		for (int32 Case = 0; Case < 7; ++Case)
		{
			UUnitDefinition* P24Ally = MakeUnit(HandId, 100, 1000, 1000.0f);
			P24Ally->Parts.Add(MakePart(OtherHandId, 100));
			UUnitDefinition* P24Enemy = MakeUnit(RootId, 20, 1000, 1.0f);
			P24Enemy->Parts.Add(MakePart(ChildId, Case == 3 ? 12 : 100));
			P24Enemy->Parts[0].ConnectedPartIds = {ChildId};
			P24Enemy->Parts[1].ConnectedPartIds = {RootId};
			P24Enemy->Parts[0].ConnectionCoefficient = 0.5f;
			P24Enemy->Parts[0].bProtectedByDefault = Case == 4;
			P24Enemy->Parts[1].bProtectedByDefault = Case == 5;
			USkillDefinition* P24Skill = MakeSkill(HandId, AttackType, Case == 6 ? 1.0f : 20.0f);
			P24Skill->UsageParts.PartIds.Add(OtherHandId);
			P24Skill->UsageParts.bUseRemainingPartCountAsHitCount = true;
			P24Skill->TargetMode = ESkillTargetMode::Connected;
			// 실패 메시지에서 공격 타입과 Case를 구분한다.
			const auto P24Msg = [AttackType, Case](const TCHAR* Text)
			{
				return FString::Printf(TEXT("%s [%s Case %d]"), Text,
					AttackType == EAttackType::Blunt ? TEXT("Blunt") : TEXT("Slash"), Case);
			};
			Runtime = StartRuntime(P24Ally, P24Enemy, 24, AllyId, EnemyId);
			if (!TestNotNull(*P24Msg(TEXT("P24 전투 시작")), Runtime)) { return false; }
			TestTrue(*P24Msg(TEXT("P24 차례 시작")), Runtime->BeginCurrentActivation(ActiveId, RoundNumber));
			if (Case > 0)
			{
				TestTrue(*P24Msg(TEXT("P24 대상 상태 준비")), Runtime->SetPartState(EnemyId, RootId,
					Case == 1 ? EPartState::Disabled : EPartState::Damaged));
			}
			FSkillExecutionRequest Request;
			Request.Skill = P24Skill;
			Request.UnitInstanceId = AllyId;
			Request.ExpectedRoundNumber = RoundNumber;
			Request.TargetUnitInstanceId = EnemyId;
			Request.TargetPartId = RootId;
			if (Case == 4)
			{
				// Connected 대상이 보호된 Root 하나뿐이면 게임 규칙상 실행이 거절된다.
				TestEqual(*P24Msg(TEXT("P24 보호 대상만 남으면 계획 거절")), Runtime->CanExecuteSkill(Request), ESkillExecutionFailure::Protected);
				FSkillExecutionResult RejectedResult;
				TestFalse(*P24Msg(TEXT("P24 보호 대상 실행 거절")), Runtime->ExecuteSkill(Request, RejectedResult));
				Runtime->GetUnitRuntime(EnemyId, UnitView);
				TestEqual(*P24Msg(TEXT("P24 거절 HP 불변")), UnitView.CurrentTotalHP, 1000);
				Runtime->GetUnitRuntime(AllyId, UnitView);
				TestEqual(*P24Msg(TEXT("P24 거절 AP 불변")), UnitView.CurrentActionPoints, 10);
				continue;
			}
			TestEqual(*P24Msg(TEXT("P24 사전 계획 가능")), Runtime->CanExecuteSkill(Request), ESkillExecutionFailure::None);
			Runtime->GetUnitRuntime(EnemyId, UnitView);
			TestEqual(*P24Msg(TEXT("P24 사전 계획 HP 불변")), UnitView.CurrentTotalHP, 1000);
			Runtime->GetUnitRuntime(AllyId, UnitView);
			TestEqual(*P24Msg(TEXT("P24 사전 계획 AP 불변")), UnitView.CurrentActionPoints, 10);
			FSkillExecutionResult Result;
			TestTrue(*P24Msg(TEXT("P24 실행")), Runtime->ExecuteSkill(Request, Result));
			TestEqual(*P24Msg(TEXT("P24 두 직접 Hit")), Result.DirectResults.Num(), 2);
			TestEqual(*P24Msg(TEXT("P24 전이 첫 Hit 분산 제외 및 두 경로 별도 기록")),
				Result.SecondaryResults.Num(), Case == 4 ? 0 : Case == 0 ? 3 : 4);
			if (Result.SecondaryResults.Num() == 4)
			{
				TestEqual(*P24Msg(TEXT("P24 첫 Hit Connected 우선")), Result.SecondaryResults[0].DamageType, ESecondaryDamageType::Connected);
				TestEqual(*P24Msg(TEXT("P24 둘째 Hit Connected 우선")), Result.SecondaryResults[2].DamageType, ESecondaryDamageType::Connected);
			}
			int32 AppliedSecondary = 0;
			int32 DispersionCount = 0;
			for (const FSecondaryDamageResult& Secondary : Result.SecondaryResults)
			{
				AppliedSecondary += Secondary.AppliedDamage;
				if (Secondary.DamageType != ESecondaryDamageType::Connected)
				{
					++DispersionCount;
					TestEqual(*P24Msg(TEXT("P24 분산 Pool과 보호 몫")), Secondary.AllocatedDamage,
						Case >= 5 ? 0 : Case <= 1 ? 4 : 15);
				}
			}
			TestEqual(*P24Msg(TEXT("P24 상태별 발동 횟수")), DispersionCount, Case == 4 ? 0 : Case == 0 ? 1 : 2);
			TestEqual(*P24Msg(TEXT("P24 HP 부족과 보호 몫 재분배 없음")), AppliedSecondary,
				Case >= 4 ? 0 : Case == 3 ? 12 : Case == 2 ? 50 : Case == 1 ? 28 : 24);
			Runtime->GetUnitRuntime(EnemyId, UnitView);
			TestEqual(*P24Msg(TEXT("P24 실제 직접 다음 2차 정산 HP")), UnitView.CurrentTotalHP,
				1000 - (Case == 4 ? 0 : Case == 6 ? 2 : 40) - AppliedSecondary);
		}
	}
	return true;
}
#endif
