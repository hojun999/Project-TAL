#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Battle/Skills/SkillDefinition.h"
#include "Equipment/EquipmentDefinition.h"
#include "Equipment/EquipmentTypes.h"
#include "Equipment/PartyEquipmentState.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

// 실제 장산범 콘텐츠 자산으로 TASK-17 완료 조건 6개를 검사한다. 자산은 읽기만 하고 필중 복제본만 수정한다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJangsanContentTest, "ProjectTAL.P24.JangsanContent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Unity 빌드에서 다른 cpp의 지역 변수(Body, Tail 등)를 가리지 않도록 이름 있는 namespace로 둔다.
namespace JangsanContentTestParts
{
	const FName Head(TEXT("j_head"));
	const FName Body(TEXT("j_body"));
	const FName RightFront(TEXT("j_leg_right_front"));
	const FName LeftFront(TEXT("j_leg_left_front"));
	const FName RightBack(TEXT("j_leg_right_back"));
	const FName LeftBack(TEXT("j_leg_left_back"));
	const FName Tail(TEXT("j_tail"));

	template <typename T>
	T* LoadAsset(const TCHAR* Path)
	{
		return LoadObject<T>(nullptr, Path);
	}

	// 명중 운을 없애기 위해 원본 대신 임시 복제본만 필중으로 바꾼다.
	USkillDefinition* MakeSureHit(const USkillDefinition* Source)
	{
		USkillDefinition* Copy = DuplicateObject<USkillDefinition>(Source, GetTransientPackage());
		Copy->bAlwaysHits = true;
		return Copy;
	}

	struct FJangsanBattle
	{
		UBattleRuntime* Runtime = nullptr;
		FGuid AllyId;
		FGuid EnemyId;
	};

	FJangsanBattle StartJangsanBattle(UUnitDefinition* Ally, UEquipmentDefinition* Weapon,
		UUnitDefinition* Jangsan, const int32 Seed)
	{
		FJangsanBattle Battle;
		UBattleRuntime* Runtime = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Runtime);
		const FGuid CharacterId = FGuid::NewGuid();
		FEquipmentInstance Instance;
		if (!Party->RegisterCharacter(CharacterId, Ally) || !Party->CreateAndAddEquipment(Weapon, Instance)
			|| !Party->TryEquip(CharacterId, EEquipmentSlot::MainHand, Instance.EquipmentInstanceId).bSuccess)
		{
			return Battle;
		}
		FBattleParticipantInput AllyInput;
		AllyInput.Definition = Ally;
		AllyInput.PartyEquipmentState = Party;
		AllyInput.CharacterId = CharacterId;
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = Jangsan;
		if (!Runtime->StartBattle({AllyInput}, {EnemyInput}, Seed))
		{
			return Battle;
		}
		Battle.Runtime = Runtime;
		Battle.AllyId = Runtime->GetAllies()[0].UnitInstanceId;
		Battle.EnemyId = Runtime->GetEnemies()[0].UnitInstanceId;
		return Battle;
	}

	// 원하는 유닛의 차례가 올 때까지 다른 유닛은 대기시킨다.
	bool BeginTurnOf(UBattleRuntime* Runtime, const FGuid& UnitId, int32& OutRound)
	{
		for (int32 Attempt = 0; Attempt < 8; ++Attempt)
		{
			FGuid ActiveId;
			if (!Runtime->BeginCurrentActivation(ActiveId, OutRound))
			{
				return false;
			}
			if (ActiveId == UnitId)
			{
				return true;
			}
			FBattleActionRequest Wait;
			Wait.UnitInstanceId = ActiveId;
			Wait.ExpectedRoundNumber = OutRound;
			Wait.Type = EBattleActionType::Wait;
			FActionCommitResult Commit;
			if (!Runtime->ExecuteBasicAction(Wait, Commit))
			{
				return false;
			}
		}
		return false;
	}

	bool EndTurn(UBattleRuntime* Runtime, const FGuid& UnitId, const int32 Round)
	{
		FBattleActionRequest Wait;
		Wait.UnitInstanceId = UnitId;
		Wait.ExpectedRoundNumber = Round;
		Wait.Type = EBattleActionType::Wait;
		FActionCommitResult Commit;
		return Runtime->ExecuteBasicAction(Wait, Commit);
	}

	// 아군은 한 차례 안에서 AP를 채워 같은 조건의 공격을 반복한다.
	bool Attack(UBattleRuntime* Runtime, USkillDefinition* Skill, const FGuid& ActorId, const int32 Round,
		const FGuid& TargetId, const FName PartId, FSkillExecutionResult& OutResult)
	{
		const FBattleUnitRuntime* Actor = Runtime->FindUnitRuntime(ActorId);
		if (Actor && Actor->Definition && Actor->Definition->bUsesActionPoints)
		{
			Runtime->ChangeActionPoints(ActorId, Actor->MaxActionPoints);
		}
		FSkillExecutionRequest Request;
		Request.Skill = Skill;
		Request.UnitInstanceId = ActorId;
		Request.ExpectedRoundNumber = Round;
		Request.TargetUnitInstanceId = TargetId;
		Request.TargetPartId = PartId;
		return Runtime->ExecuteSkill(Request, OutResult);
	}

	TSet<FName> DirectPartSet(const FSkillExecutionResult& Result)
	{
		TSet<FName> Parts;
		for (const FSkillDirectTargetResult& Direct : Result.DirectResults)
		{
			Parts.Add(Direct.TargetPartId);
		}
		return Parts;
	}
}

bool FJangsanContentTest::RunTest(const FString& Parameters)
{
	using namespace JangsanContentTestParts;
	UUnitDefinition* Jangsan = LoadAsset<UUnitDefinition>(TEXT("/Game/DataAssets/UnitDefinition/Enemy/UDA_Jangsan.UDA_Jangsan"));
	UUnitDefinition* Dolsoe = LoadAsset<UUnitDefinition>(TEXT("/Game/DataAssets/UnitDefinition/Ally/UDA_Dolsoe.UDA_Dolsoe"));
	UUnitDefinition* Musa = LoadAsset<UUnitDefinition>(TEXT("/Game/DataAssets/UnitDefinition/Ally/UDA_Musa.UDA_Musa"));
	UEquipmentDefinition* Staff = LoadAsset<UEquipmentDefinition>(TEXT("/Game/DataAssets/EquipmentDefinition/Weapon/DA_Equipment_Staff.DA_Equipment_Staff"));
	UEquipmentDefinition* Sword = LoadAsset<UEquipmentDefinition>(TEXT("/Game/DataAssets/EquipmentDefinition/Weapon/DA_Equipment_Sword.DA_Equipment_Sword"));
	USkillDefinition* Claw = LoadAsset<USkillDefinition>(TEXT("/Game/DataAssets/SkillDefinition/Active/DA_Skill_Jangsanbeom_Claw.DA_Skill_Jangsanbeom_Claw"));
	USkillDefinition* Bite = LoadAsset<USkillDefinition>(TEXT("/Game/DataAssets/SkillDefinition/Active/DA_Skill_Jangsanbeom_Bite.DA_Skill_Jangsanbeom_Bite"));
	USkillDefinition* Mimic = LoadAsset<USkillDefinition>(TEXT("/Game/DataAssets/SkillDefinition/Active/DA_Skill_Jangsanbeom_Mimic.DA_Skill_Jangsanbeom_Mimic"));
	USkillDefinition* SingleBluntAsset = LoadAsset<USkillDefinition>(TEXT("/Game/DataAssets/SkillDefinition/Active/DA_Skill_SingleBlunt.DA_Skill_SingleBlunt"));
	USkillDefinition* ConnectedBluntAsset = LoadAsset<USkillDefinition>(TEXT("/Game/DataAssets/SkillDefinition/Active/DA_Skill_ConnectedBlunt.DA_Skill_ConnectedBlunt"));
	USkillDefinition* SingleSlashAsset = LoadAsset<USkillDefinition>(TEXT("/Game/DataAssets/SkillDefinition/Active/DA_Skill_SingleSlash.DA_Skill_SingleSlash"));
	USkillDefinition* HorizontalSlashAsset = LoadAsset<USkillDefinition>(TEXT("/Game/DataAssets/SkillDefinition/Active/DA_Skill_HorizontalSlash.DA_Skill_HorizontalSlash"));
	for (const UObject* Asset : TArray<const UObject*>{Jangsan, Dolsoe, Musa, Staff, Sword, Claw, Bite, Mimic,
		SingleBluntAsset, ConnectedBluntAsset, SingleSlashAsset, HorizontalSlashAsset})
	{
		if (!TestNotNull(TEXT("실제 자산 불러오기"), Asset))
		{
			return false;
		}
	}
	FString Error;
	TestTrue(TEXT("장산범 정의 검증"), Jangsan->ValidateDefinition(Error));
	USkillDefinition* SingleBlunt = MakeSureHit(SingleBluntAsset);
	USkillDefinition* ConnectedBlunt = MakeSureHit(ConnectedBluntAsset);
	USkillDefinition* SingleSlash = MakeSureHit(SingleSlashAsset);
	USkillDefinition* HorizontalSlash = MakeSureHit(HorizontalSlashAsset);

	// 조건 1: 7부위 값과 부위별 방어·저항·절단
	struct FExpectedPart
	{
		FName Id;
		int32 HP;
		float Defense;
		int32 BluntResistance;
		int32 SlashResistance; // -1은 절단 불가
		int32 Layer;
	};
	const TArray<FExpectedPart> ExpectedParts = {
		{Head, 150, 100.0f, 90, -1, 0}, {Body, 220, 20.0f, 132, -1, 1},
		{RightFront, 120, 10.0f, 72, 108, 1}, {LeftFront, 120, 10.0f, 72, 108, 1},
		{RightBack, 145, 15.0f, 87, -1, 2}, {LeftBack, 145, 15.0f, 87, -1, 2},
		{Tail, 120, 10.0f, 72, 54, 1}};
	TestEqual(TEXT("C1 부위 수"), Jangsan->Parts.Num(), 7);
	TestEqual(TEXT("C1 전체 HP"), Jangsan->MaxTotalHP, 1170);
	TestEqual(TEXT("C1 타격 배율"), Jangsan->AttackTypeMultipliers.FindRef(EAttackType::Blunt), 1.0f);
	TestEqual(TEXT("C1 참격 배율"), Jangsan->AttackTypeMultipliers.FindRef(EAttackType::Slash), 0.8f);
	for (const FExpectedPart& Expected : ExpectedParts)
	{
		const FPartDefinition* Part = Jangsan->FindPartDefinition(Expected.Id);
		if (!TestNotNull(*FString::Printf(TEXT("C1 %s 존재"), *Expected.Id.ToString()), Part))
		{
			return false;
		}
		float Defense = -1.0f;
		Jangsan->GetPartBaseDefense(Expected.Id, Defense);
		const FPartTypeDefinition& BluntType = Part->AttackTypes.FindChecked(EAttackType::Blunt);
		const FPartTypeDefinition& SlashType = Part->AttackTypes.FindChecked(EAttackType::Slash);
		const FString Id = Expected.Id.ToString();
		TestEqual(*FString::Printf(TEXT("C1 %s HP"), *Id), Part->MaxHP, Expected.HP);
		TestEqual(*FString::Printf(TEXT("C1 %s 방어"), *Id), Defense, Expected.Defense);
		TestTrue(*FString::Printf(TEXT("C1 %s 타격 손상 가능"), *Id), BluntType.bCanDestroy);
		TestEqual(*FString::Printf(TEXT("C1 %s 타격 저항"), *Id), BluntType.DestructionResistance, Expected.BluntResistance);
		TestEqual(*FString::Printf(TEXT("C1 %s 절단 가능"), *Id), SlashType.bCanDestroy, Expected.SlashResistance >= 0);
		if (Expected.SlashResistance >= 0)
		{
			TestEqual(*FString::Printf(TEXT("C1 %s 절단 저항"), *Id), SlashType.DestructionResistance, Expected.SlashResistance);
		}
		TestEqual(*FString::Printf(TEXT("C1 %s Layer"), *Id), Part->HorizontalLayer, Expected.Layer);
		TestEqual(*FString::Printf(TEXT("C1 %s 핵심 부위"), *Id), Part->bCorePart, Expected.Id == Head);
		TestTrue(*FString::Printf(TEXT("C1 %s 종속 절단 없음"), *Id), Part->SeveredDependentPartIds.IsEmpty());
	}
	TestEqual(TEXT("C1 사망 조건 수"), Jangsan->DeathConditions.Num(), 2);
	TestTrue(TEXT("C1 전체 HP 사망 조건"), Jangsan->DeathConditions.ContainsByPredicate([](const FDeathConditionDefinition& C)
		{ return C.Type == EDeathConditionType::TotalHPDepleted; }));
	TestTrue(TEXT("C1 머리 HP 사망 조건"), Jangsan->DeathConditions.ContainsByPredicate([](const FDeathConditionDefinition& C)
		{ return C.Type == EDeathConditionType::AnyPartDepleted && C.PartIds == TArray<FName>{Head}; }));

	int32 Round = 0;
	FSkillExecutionResult Result;
	{
		FJangsanBattle Battle = StartJangsanBattle(Dolsoe, Staff, Jangsan, 11);
		if (!TestNotNull(TEXT("C1 돌쇠 전투 시작"), Battle.Runtime)
			|| !TestTrue(TEXT("C1 돌쇠 차례"), BeginTurnOf(Battle.Runtime, Battle.AllyId, Round)))
		{
			return false;
		}
		UBattleRuntime* Runtime = Battle.Runtime;
		int32 ExpectedTotal = Jangsan->MaxTotalHP;
		for (const FExpectedPart& Expected : ExpectedParts)
		{
			const int32 ExpectedDamage = FMath::FloorToInt32(42.0 * 100.0 / (100.0 + Expected.Defense));
			TestTrue(TEXT("C1 단일 타격 실행"), Attack(Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, Expected.Id, Result));
			TestEqual(*FString::Printf(TEXT("C1 %s 방어 적용 피해"), *Expected.Id.ToString()),
				Result.DirectDamageResult.FinalDamage, ExpectedDamage);
			ExpectedTotal -= ExpectedDamage;
		}
		TestEqual(TEXT("C1 전체 HP 감소"), Runtime->FindUnitRuntime(Battle.EnemyId)->CurrentTotalHP, ExpectedTotal);
		// 누적이 저항과 같으면 유지, 초과하면 손상
		Runtime->SetPartTypeAccumulation(Battle.EnemyId, Body, EAttackType::Blunt, 132 - 35);
		Attack(Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, Body, Result);
		TestEqual(TEXT("C1 몸통 누적=저항이면 정상 유지"), Runtime->FindUnitRuntime(Battle.EnemyId)->FindPart(Body)->State, EPartState::Normal);
		Attack(Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, Body, Result);
		TestEqual(TEXT("C1 몸통 저항 초과 손상"), Runtime->FindUnitRuntime(Battle.EnemyId)->FindPart(Body)->State, EPartState::Damaged);
		Attack(Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, RightFront, Result);
		TestEqual(TEXT("C1 앞발 타격 누적 76>72 손상"), Runtime->FindUnitRuntime(Battle.EnemyId)->FindPart(RightFront)->State, EPartState::Damaged);
	}
	{
		FJangsanBattle Battle = StartJangsanBattle(Musa, Sword, Jangsan, 12);
		if (!TestNotNull(TEXT("C1 무사 전투 시작"), Battle.Runtime)
			|| !TestTrue(TEXT("C1 무사 차례"), BeginTurnOf(Battle.Runtime, Battle.AllyId, Round)))
		{
			return false;
		}
		for (const FName PartId : {RightFront, LeftFront, Tail})
		{
			const int32 Resistance = Jangsan->FindPartDefinition(PartId)->AttackTypes.FindChecked(EAttackType::Slash).DestructionResistance;
			int32 Hits = 0;
			int32 Damage = 0;
			while (Hits < 10 && Battle.Runtime->FindUnitRuntime(Battle.EnemyId)->FindPart(PartId)->State != EPartState::Severed)
			{
				if (!TestTrue(TEXT("C1 단일 참격 실행"), Attack(Battle.Runtime, SingleSlash, Battle.AllyId, Round, Battle.EnemyId, PartId, Result)))
				{
					break;
				}
				Damage = Result.DirectDamageResult.FinalDamage;
				++Hits;
			}
			TestEqual(*FString::Printf(TEXT("C1 %s 참격 피해(38x100/110x0.8)"), *PartId.ToString()), Damage, 27);
			TestEqual(*FString::Printf(TEXT("C1 %s 저항 초과 시점 절단"), *PartId.ToString()), Hits, Damage > 0 ? Resistance / Damage + 1 : -1);
			const FPartRuntime* Part = Battle.Runtime->FindUnitRuntime(Battle.EnemyId)->FindPart(PartId);
			TestTrue(*FString::Printf(TEXT("C1 %s 절단 후 HP 0"), *PartId.ToString()), Part->State == EPartState::Severed && Part->CurrentHP == 0);
		}
	}

	// 조건 2: 같은 필중 단일 타격으로 머리 직접 처치와 몸통 손상·분산 처치 횟수 비교
	const auto CountKillHits = [&](const FName PartId, int32& OutHits, bool& bOutDispersion, int32& OutTotalHP, int32& OutHeadHP)
	{
		OutHits = 0;
		bOutDispersion = false;
		FJangsanBattle Battle = StartJangsanBattle(Dolsoe, Staff, Jangsan, 21);
		if (!Battle.Runtime || !BeginTurnOf(Battle.Runtime, Battle.AllyId, Round))
		{
			return false;
		}
		while (OutHits < 60 && !Battle.Runtime->IsUnitDead(Battle.EnemyId))
		{
			if (!Attack(Battle.Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, PartId, Result))
			{
				return false;
			}
			++OutHits;
			bOutDispersion |= Result.SecondaryResults.ContainsByPredicate([](const FSecondaryDamageResult& S)
				{ return S.DamageType == ESecondaryDamageType::DamagedDispersion && S.AppliedDamage > 0; });
		}
		const FBattleUnitRuntime* Enemy = Battle.Runtime->FindUnitRuntime(Battle.EnemyId);
		OutTotalHP = Enemy->CurrentTotalHP;
		OutHeadHP = Enemy->FindPart(Head)->CurrentHP;
		return Enemy->IsDead();
	};
	int32 HeadHits = 0, BodyHits = 0, TotalHP = 0, HeadHP = 0;
	bool bDispersion = false;
	if (TestTrue(TEXT("C2 머리 직접 처치"), CountKillHits(Head, HeadHits, bDispersion, TotalHP, HeadHP)))
	{
		TestTrue(TEXT("C2 머리 HP 0 사망(전체 HP 남음)"), HeadHP == 0 && TotalHP > 0);
		AddInfo(FString::Printf(TEXT("C2 머리 직접: %d회 처치, 남은 전체 HP %d"), HeadHits, TotalHP));
	}
	if (TestTrue(TEXT("C2 몸통 분산 처치"), CountKillHits(Body, BodyHits, bDispersion, TotalHP, HeadHP)))
	{
		TestTrue(TEXT("C2 몸통 손상 분산 발생"), bDispersion);
		AddInfo(FString::Printf(TEXT("C2 몸통 손상·분산: %d회 처치, 남은 전체 HP %d, 남은 머리 HP %d"), BodyHits, TotalHP, HeadHP));
	}
	TestNotEqual(TEXT("C2 두 공략의 처치 횟수 차이 존재"), HeadHits, BodyHits);
	if (HeadHits != 8 || BodyHits != 21)
	{
		AddWarning(FString::Printf(TEXT("C2 설계 계산값(머리 8회, 몸통 21회)과 다름: 머리 %d회, 몸통 %d회"), HeadHits, BodyHits));
	}

	// 조건 3·6: 앞발 절단 수별 할퀴기 Hit와 AI 후보·Weight
	const FAIActionDefinition* ClawAction = Jangsan->AIActionOptions.FindByPredicate([Claw](const FAIActionDefinition& A) { return A.Skill == Claw; });
	const FAIActionDefinition* BiteAction = Jangsan->AIActionOptions.FindByPredicate([Bite](const FAIActionDefinition& A) { return A.Skill == Bite; });
	const FAIActionDefinition* MimicAction = Jangsan->AIActionOptions.FindByPredicate([Mimic](const FAIActionDefinition& A) { return A.Skill == Mimic; });
	if (!TestTrue(TEXT("C6 AI 행동 3개"), Jangsan->AIActionOptions.Num() == 3 && ClawAction && BiteAction && MimicAction))
	{
		return false;
	}
	TestTrue(TEXT("C6 할퀴기 Weight 45, 남은 앞발 1개면 30"), ClawAction->Source == EAIActionSource::OwnSkill && ClawAction->Weight == 45
		&& ClawAction->RemainingUsagePartCountWeights.Num() == 1 && ClawAction->RemainingUsagePartCountWeights.FindRef(1) == 30);
	TestTrue(TEXT("C6 깨물기 Weight 35"), BiteAction->Source == EAIActionSource::OwnSkill && BiteAction->Weight == 35);
	TestTrue(TEXT("C6 모방 Weight 20"), MimicAction->Source == EAIActionSource::Mimic && MimicAction->Weight == 20);

	const TArray<FName> FrontLegs = {RightFront, LeftFront};
	for (int32 Severed = 0; Severed <= 2; ++Severed)
	{
		const auto StartWithSevered = [&](const int32 Seed)
		{
			FJangsanBattle Battle = StartJangsanBattle(Dolsoe, Staff, Jangsan, Seed);
			for (int32 Index = 0; Battle.Runtime && Index < Severed; ++Index)
			{
				Battle.Runtime->SetPartState(Battle.EnemyId, FrontLegs[Index], EPartState::Severed);
			}
			return Battle;
		};
		// 할퀴기 직접 실행
		FJangsanBattle Battle = StartWithSevered(31);
		if (!TestNotNull(TEXT("C3 전투 시작"), Battle.Runtime)
			|| !TestTrue(TEXT("C3 장산범 차례"), BeginTurnOf(Battle.Runtime, Battle.EnemyId, Round)))
		{
			return false;
		}
		const bool bExecuted = Attack(Battle.Runtime, Claw, Battle.EnemyId, Round, Battle.AllyId, TEXT("d_chest"), Result);
		if (Severed < 2)
		{
			TestTrue(*FString::Printf(TEXT("C3 앞발 %d개 절단 할퀴기 실행"), Severed), bExecuted);
			TestEqual(*FString::Printf(TEXT("C3 앞발 %d개 절단 Hit 수"), Severed), Result.BodyStateResult.HitCount, 2 - Severed);
			TestEqual(*FString::Printf(TEXT("C3 앞발 %d개 절단 실제 타격 수"), Severed), Result.DirectResults.Num(), 2 - Severed);
		}
		else
		{
			TestFalse(TEXT("C3 양앞발 절단 할퀴기 사용 불가"), bExecuted);
			TestEqual(TEXT("C3 양앞발 절단 실패 원인"), Result.Failure, ESkillExecutionFailure::UsagePartsUnavailable);
		}

		// AI 선택: 기록 없음이므로 모방 제외, 남은 앞발 수로 할퀴기 Weight가 바뀐다.
		const int32 ClawWeight = Severed == 0 ? 45 : Severed == 1 ? 30 : 0;
		const int32 TotalWeight = ClawWeight + 35;
		int32 ClawPicks = 0;
		for (int32 Seed = 100; Seed < 140; ++Seed)
		{
			FJangsanBattle AIBattle = StartWithSevered(Seed);
			FAIActionDecision Decision;
			if (!AIBattle.Runtime || !BeginTurnOf(AIBattle.Runtime, AIBattle.EnemyId, Round)
				|| !TestTrue(TEXT("C6 적 차례 실행"), AIBattle.Runtime->RunEnemyActivation(AIBattle.EnemyId, Round, Decision)))
			{
				AddError(FString::Printf(TEXT("C6 seed %d 적 차례 실패"), Seed));
				continue;
			}
			USkillDefinition* ExpectedSkill =Decision.ActionRoll <= ClawWeight ? Claw : Bite;
			TestTrue(*FString::Printf(TEXT("C6 절단 %d seed %d Roll 범위"), Severed, Seed), Decision.ActionRoll >= 1 && Decision.ActionRoll <= TotalWeight);
			TestEqual(*FString::Printf(TEXT("C6 절단 %d seed %d Weight 구간 선택"), Severed, Seed), Decision.Skill.Get(), ExpectedSkill);
			TestTrue(TEXT("C5 기록 없음 모방 제외"), Decision.Source != EAIActionSource::Mimic);
			if (Decision.Skill == Claw)
			{
				++ClawPicks;
				TestEqual(TEXT("C3 AI 할퀴기 Hit 수"), Decision.SkillResult.BodyStateResult.HitCount, 2 - Severed);
			}
		}
		AddInfo(FString::Printf(TEXT("C6 앞발 %d개 절단: 40 seed 중 할퀴기 %d회 (Weight %d/%d)"), Severed, ClawPicks, ClawWeight, TotalWeight));
		if (Severed < 2)
		{
			TestTrue(TEXT("C6 할퀴기 선택됨"), ClawPicks > 0);
		}
		else
		{
			TestEqual(TEXT("C6 양앞발 절단 할퀴기 후보 제외"), ClawPicks, 0);
		}
	}

	// 조건 4: 가로 참격은 Horizontal Layer만 따르고 Adjacency 분산과 섞이지 않는다.
	{
		FJangsanBattle Battle = StartJangsanBattle(Musa, Sword, Jangsan, 41);
		if (!TestNotNull(TEXT("C4 전투 시작"), Battle.Runtime)
			|| !TestTrue(TEXT("C4 무사 차례"), BeginTurnOf(Battle.Runtime, Battle.AllyId, Round)))
		{
			return false;
		}
		struct FHorizontalCase
		{
			FName Target;
			TSet<FName> Expected;
		};
		const TArray<FHorizontalCase> Cases = {
			{Body, {Body, RightFront, LeftFront, Tail}}, {Head, {Head}}, {LeftBack, {LeftBack, RightBack}}};
		for (const FHorizontalCase& Case : Cases)
		{
			TestTrue(TEXT("C4 가로 참격 실행"), Attack(Battle.Runtime, HorizontalSlash, Battle.AllyId, Round, Battle.EnemyId, Case.Target, Result));
			const TSet<FName> Parts = DirectPartSet(Result);
			TestTrue(*FString::Printf(TEXT("C4 %s 지정 대상 = 같은 Layer"), *Case.Target.ToString()),
				Parts.Num() == Case.Expected.Num() && Parts.Includes(Case.Expected));
			TestTrue(*FString::Printf(TEXT("C4 %s 지정 2차 피해 없음"), *Case.Target.ToString()), Result.SecondaryResults.IsEmpty());
		}
		// 손상된 몸통 기점 분산은 Adjacency로만 가고 직접 대상은 그대로 Layer다.
		Battle.Runtime->SetPartState(Battle.EnemyId, Body, EPartState::Damaged);
		TestTrue(TEXT("C4 손상 몸통 가로 참격"), Attack(Battle.Runtime, HorizontalSlash, Battle.AllyId, Round, Battle.EnemyId, Body, Result));
		const TSet<FName> Parts = DirectPartSet(Result);
		TestTrue(TEXT("C4 손상 몸통 직접 대상 = Layer 1"), Parts.Num() == 4 && !Parts.Contains(Head) && !Parts.Contains(LeftBack));
		TestTrue(TEXT("C4 몸통 분산은 연결 부위(머리 포함)로만"), Result.SecondaryResults.ContainsByPredicate([](const FSecondaryDamageResult& S)
			{ return S.StartingPartId == Body && S.ReceiverPartId == Head && S.DamageType == ESecondaryDamageType::DamagedDispersion; }));
	}

	// 조건 5: 모방 기록 갱신과 균등 선택
	{
		FJangsanBattle Battle = StartJangsanBattle(Dolsoe, Staff, Jangsan, 51);
		if (!TestNotNull(TEXT("C5 전투 시작"), Battle.Runtime)
			|| !TestTrue(TEXT("C5 돌쇠 차례"), BeginTurnOf(Battle.Runtime, Battle.AllyId, Round)))
		{
			return false;
		}
		TestTrue(TEXT("C5 시작 시 기록 없음"), Battle.Runtime->GetRecordedPlayerAttacks().IsEmpty());
		Attack(Battle.Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, Body, Result);
		TestTrue(TEXT("C5 첫 사용 기록 1개"), Battle.Runtime->GetRecordedPlayerAttacks().Num() == 1
			&& Battle.Runtime->GetRecordedPlayerAttacks()[0].BaseDamage == 42.0f);
		SingleBlunt->BaseDamage = 50.0f; // 같은 스킬 재사용 시 최신 값으로 갱신되는지 보려고 복제본만 바꾼다.
		Attack(Battle.Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, Body, Result);
		TestTrue(TEXT("C5 같은 스킬 재사용 기록 갱신·개수 유지"), Battle.Runtime->GetRecordedPlayerAttacks().Num() == 1
			&& Battle.Runtime->GetRecordedPlayerAttacks()[0].Definition == SingleBlunt
			&& Battle.Runtime->GetRecordedPlayerAttacks()[0].BaseDamage == 50.0f);
		SingleBlunt->BaseDamage = 42.0f;
	}
	TSet<const USkillDefinition*> Mimicked;
	int32 MimicPicks = 0;
	for (int32 Seed = 200; Seed < 260; ++Seed)
	{
		FJangsanBattle Battle = StartJangsanBattle(Dolsoe, Staff, Jangsan, Seed);
		FAIActionDecision Decision;
		if (!Battle.Runtime || !BeginTurnOf(Battle.Runtime, Battle.AllyId, Round)
			|| !Attack(Battle.Runtime, SingleBlunt, Battle.AllyId, Round, Battle.EnemyId, Tail, Result)
			|| !Attack(Battle.Runtime, ConnectedBlunt, Battle.AllyId, Round, Battle.EnemyId, Tail, Result)
			|| !EndTurn(Battle.Runtime, Battle.AllyId, Round)
			|| !BeginTurnOf(Battle.Runtime, Battle.EnemyId, Round)
			|| !Battle.Runtime->RunEnemyActivation(Battle.EnemyId, Round, Decision))
		{
			AddError(FString::Printf(TEXT("C5 seed %d 진행 실패"), Seed));
			continue;
		}
		TestEqual(TEXT("C5 서로 다른 기록 2개"), Battle.Runtime->GetRecordedPlayerAttacks().Num(), 2);
		TestTrue(TEXT("C6 기록 있음 Roll 범위 1~100"), Decision.ActionRoll >= 1 && Decision.ActionRoll <= 100);
		TestEqual(TEXT("C6 모방 Weight 구간(81~100)"), Decision.Source == EAIActionSource::Mimic, Decision.ActionRoll > 80);
		if (Decision.Source == EAIActionSource::Mimic)
		{
			++MimicPicks;
			Mimicked.Add(Decision.MimickedDefinition.Get());
		}
	}
	AddInfo(FString::Printf(TEXT("C5 60 seed 중 모방 %d회, 서로 다른 원본 %d개"), MimicPicks, Mimicked.Num()));
	TestTrue(TEXT("C5 여러 seed에서 두 기록 모두 선택"), Mimicked.Contains(SingleBlunt) && Mimicked.Contains(ConnectedBlunt));
	return true;
}
#endif
