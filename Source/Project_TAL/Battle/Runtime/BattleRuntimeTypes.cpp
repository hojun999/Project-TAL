#include "BattleRuntimeTypes.h"

#include "UnitDefinition.h"

const FPartRuntime* FBattleUnitRuntime::FindPart(const FName PartId) const
{
	return Parts.FindByPredicate([PartId](const FPartRuntime& Part)
	{
		return Part.PartId == PartId;
	});
}

bool FBattleUnitRuntime::IsDead() const
{
	if (!Definition)
	{
		return false;
	}

	if (Definition->DeathConditions.IsEmpty())
	{
		return CurrentTotalHP <= 0;
	}

	for (const FDeathConditionDefinition& Condition : Definition->DeathConditions)
	{
		switch (Condition.Type)
		{
		case EDeathConditionType::TotalHPDepleted:
			if (CurrentTotalHP <= 0)
			{
				return true;
			}
			break;

		case EDeathConditionType::AnyPartDepleted:
			for (const FName PartId : Condition.PartIds)
			{
				const FPartRuntime* Part = FindPart(PartId);
				if (Part && Part->CurrentHP <= 0)
				{
					return true;
				}
			}
			break;

		case EDeathConditionType::AllPartsDepleted:
			if (!Condition.PartIds.IsEmpty())
			{
				bool bAllDepleted = true;
				for (const FName PartId : Condition.PartIds)
				{
					const FPartRuntime* Part = FindPart(PartId);
					if (!Part || Part->CurrentHP > 0)
					{
						bAllDepleted = false;
						break;
					}
				}

				if (bAllDepleted)
				{
					return true;
				}
			}
			break;
		}
	}

	return false;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "BattleRuntime.h"
#include "Equipment/PartyEquipmentState.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBattleRuntimeDataBoundaryTest, "ProjectTAL.P01.BattleRuntimeDataBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleRuntimeDataBoundaryTest::RunTest(const FString& Parameters)
{
	const auto MakeUnit = [](const FName PartId, const int32 PartHP, const int32 TotalHP, const float Speed,
		const bool bUsesActionPoints)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = TotalHP;
		Unit->Speed = Speed;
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
	UUnitDefinition* AllyDefinition = MakeUnit(BodyId, 50, 100, 100.0f, true);
	AllyDefinition->Guard.PartId = BodyId;
	AllyDefinition->Guard.BaseDamageReduction = 0.5f;
	UUnitDefinition* FirstMonsterDefinition = MakeUnit(TEXT("Head"), 30, 60, 0.0f, false);
	UUnitDefinition* SecondMonsterDefinition = MakeUnit(TEXT("Core"), 20, 40, 0.0f, false);

	UBattleRuntime* Battle = NewObject<UBattleRuntime>();
	UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Battle);
	const FGuid AllyAId = FGuid::NewGuid();
	const FGuid AllyBId = FGuid::NewGuid();
	if (!TestTrue(TEXT("P01 아군 두 명을 장비 없이 파티에 등록한다"),
		Party->RegisterCharacter(AllyAId, AllyDefinition) && Party->RegisterCharacter(AllyBId, AllyDefinition)))
	{
		return false;
	}

	FStageUnitState InputStageA;
	InputStageA.UnitInstanceId = AllyAId;
	InputStageA.CurrentTotalHP = 80;
	InputStageA.CurrentActionPoints = 3;
	FStagePartState& InputBodyA = InputStageA.Parts.AddDefaulted_GetRef();
	InputBodyA.PartId = BodyId;
	InputBodyA.CurrentHP = 40;

	const auto MakeAllyInput = [&](const FGuid CharacterId, const FStageUnitState& StageState)
	{
		FBattleParticipantInput Input;
		Input.Definition = AllyDefinition;
		Input.PartyEquipmentState = Party;
		Input.CharacterId = CharacterId;
		Input.StageState = StageState;
		return Input;
	};
	const auto MakeEnemyInput = [](UUnitDefinition* Definition)
	{
		FBattleParticipantInput Input;
		Input.Definition = Definition;
		return Input;
	};
	const TArray<FBattleParticipantInput> EnemyInputs = {
		MakeEnemyInput(FirstMonsterDefinition), MakeEnemyInput(SecondMonsterDefinition)};

	// (1) 같은 Definition 아군 2명(복원·신규)과 서로 다른 Definition 몬스터 2마리로 2:2 시작
	if (!TestTrue(TEXT("P01 아군 2명과 적 2마리로 전투를 시작한다"),
		Battle->StartBattle({MakeAllyInput(AllyAId, InputStageA), MakeAllyInput(AllyBId, FStageUnitState())},
			EnemyInputs, 1)))
	{
		return false;
	}
	TArray<FGuid> AllyIds;
	TArray<FGuid> EnemyIds;
	Battle->GetUnitInstanceIds(EBattleSide::Ally, AllyIds);
	Battle->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
	if (!TestEqual(TEXT("P01 아군 Runtime은 2개다"), AllyIds.Num(), 2)
		|| !TestEqual(TEXT("P01 적 Runtime은 2개다"), EnemyIds.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("P01 아군 Runtime ID는 CharacterId와 같다"), AllyIds.Contains(AllyAId) && AllyIds.Contains(AllyBId));
	TSet<FGuid> UniqueIds(AllyIds);
	UniqueIds.Append(EnemyIds);
	TestEqual(TEXT("P01 네 유닛의 Runtime ID는 모두 다르다"), UniqueIds.Num(), 4);
	TestFalse(TEXT("P01 네 유닛의 Runtime ID는 모두 유효하다"), UniqueIds.Contains(FGuid()));

	FBattleUnitRuntime UnitA;
	FBattleUnitRuntime UnitB;
	FBattleUnitRuntime EnemyOne;
	FBattleUnitRuntime EnemyTwo;
	const auto ReadAll = [&]()
	{
		return Battle->GetUnitRuntime(AllyAId, UnitA) && Battle->GetUnitRuntime(AllyBId, UnitB)
			&& Battle->GetUnitRuntime(EnemyIds[0], EnemyOne) && Battle->GetUnitRuntime(EnemyIds[1], EnemyTwo);
	};
	if (!TestTrue(TEXT("P01 네 유닛을 ID로 조회한다"), ReadAll()))
	{
		return false;
	}
	TestEqual(TEXT("P01 A는 저장된 전체 HP로 복원된다"), UnitA.CurrentTotalHP, 80);
	TestEqual(TEXT("P01 A는 저장된 AP로 복원된다"), UnitA.CurrentActionPoints, 3);
	TestEqual(TEXT("P01 A는 저장된 부위 HP로 복원된다"), UnitA.Parts[0].CurrentHP, 40);
	TestEqual(TEXT("P01 B는 최대 전체 HP로 새로 생성된다"), UnitB.CurrentTotalHP, 100);
	TestEqual(TEXT("P01 B는 InitialActionPoints로 새로 생성된다"), UnitB.CurrentActionPoints, 2);
	TestEqual(TEXT("P01 B는 최대 부위 HP로 새로 생성된다"), UnitB.Parts[0].CurrentHP, 50);
	TestTrue(TEXT("P01 서로 다른 Definition의 적이 각자 Runtime을 가진다"),
		EnemyOne.Definition != EnemyTwo.Definition && EnemyOne.Parts[0].PartId != EnemyTwo.Parts[0].PartId);

	// (3) Snapshot: 적은 빈 Snapshot, 장비 없는 아군은 중립값 Snapshot
	for (const FBattleUnitRuntime* Enemy : {&EnemyOne, &EnemyTwo})
	{
		TestFalse(TEXT("P01 적 Snapshot은 비어 있다"), Enemy->EquipmentSnapshot.bIsSet);
		TestEqual(TEXT("P01 적 Snapshot 피해 배율은 1이다"), Enemy->EquipmentSnapshot.WeaponDamageMultiplier, 1.0f);
		TestEqual(TEXT("P01 적 Snapshot 명중 보정은 0이다"), Enemy->EquipmentSnapshot.WeaponAccuracyModifier, 0.0f);
		TestTrue(TEXT("P01 적 Snapshot 방어 보정은 비어 있다"), Enemy->EquipmentSnapshot.ArmorDefenseModifiers.IsEmpty());
	}
	for (const FBattleUnitRuntime* Ally : {&UnitA, &UnitB})
	{
		TestEqual(TEXT("P01 장비 없는 아군 Snapshot 피해 배율은 1이다"), Ally->EquipmentSnapshot.WeaponDamageMultiplier, 1.0f);
		TestEqual(TEXT("P01 장비 없는 아군 Snapshot 명중 보정은 0이다"), Ally->EquipmentSnapshot.WeaponAccuracyModifier, 0.0f);
		TestTrue(TEXT("P01 장비 없는 아군 Snapshot 방어 보정은 비어 있다"), Ally->EquipmentSnapshot.ArmorDefenseModifiers.IsEmpty());
	}

	// (2) A의 HP·부위 HP·AP를 여러 번 바꾼다
	TestTrue(TEXT("P01 A 전체 HP를 줄인다"), Battle->ChangeTotalHP(AllyAId, -10));
	TestTrue(TEXT("P01 A 전체 HP를 다시 줄인다"), Battle->ChangeTotalHP(AllyAId, -5));
	TestTrue(TEXT("P01 A 전체 HP를 회복한다"), Battle->ChangeTotalHP(AllyAId, 3));
	TestTrue(TEXT("P01 A 부위 HP를 줄인다"), Battle->ChangePartHP(AllyAId, BodyId, -15));
	TestTrue(TEXT("P01 A 부위 HP를 회복한다"), Battle->ChangePartHP(AllyAId, BodyId, 5));
	TestTrue(TEXT("P01 A AP를 줄인다"), Battle->ChangeActionPoints(AllyAId, -1));
	TestTrue(TEXT("P01 A AP를 늘린다"), Battle->ChangeActionPoints(AllyAId, 3));
	for (const FGuid& EnemyId : EnemyIds)
	{
		TestFalse(TEXT("P01 AP 없는 몬스터의 AP 변경은 거절된다"), Battle->ChangeActionPoints(EnemyId, 1));
	}

	// 차례를 넘긴다. 같은 속도의 B가 먼저면 대기로 넘기고, A는 방어로 차례를 끝낸다.
	FGuid CurrentId;
	int32 RoundNumber = 0;
	TestTrue(TEXT("P01 첫 차례를 시작한다"), Battle->BeginCurrentActivation(CurrentId, RoundNumber));
	FActionCommitResult CommitResult;
	FBattleActionRequest Request;
	Request.ExpectedRoundNumber = RoundNumber;
	if (CurrentId == AllyBId)
	{
		Request.UnitInstanceId = AllyBId;
		Request.Type = EBattleActionType::Wait;
		TestTrue(TEXT("P01 B는 대기로 차례를 넘긴다"), Battle->ExecuteBasicAction(Request, CommitResult));
		TestTrue(TEXT("P01 다음 차례를 시작한다"), Battle->BeginCurrentActivation(CurrentId, RoundNumber));
	}
	if (!TestTrue(TEXT("P01 적보다 빠른 A의 차례가 온다"), CurrentId == AllyAId))
	{
		return false;
	}
	Request.UnitInstanceId = AllyAId;
	Request.ExpectedRoundNumber = RoundNumber;
	Request.Type = EBattleActionType::Guard;
	TestTrue(TEXT("P01 A는 방어로 차례를 끝낸다"), Battle->ExecuteBasicAction(Request, CommitResult));
	TestTrue(TEXT("P01 A의 차례가 끝났다"), CommitResult.bActivationEnded);

	if (!TestTrue(TEXT("P01 차례를 넘긴 뒤 네 유닛을 다시 조회한다"), ReadAll()))
	{
		return false;
	}
	TestEqual(TEXT("P01 차례가 지나도 A 전체 HP 변경값이 유지된다"), UnitA.CurrentTotalHP, 68);
	TestEqual(TEXT("P01 차례가 지나도 A 부위 HP 변경값이 유지된다"), UnitA.Parts[0].CurrentHP, 30);
	TestEqual(TEXT("P01 차례가 지나도 A AP 변경값이 유지된다(5에서 방어 비용 1 차감)"), UnitA.CurrentActionPoints, 4);
	TestTrue(TEXT("P01 A는 방어 중이다"), UnitA.bIsGuarding);
	TestEqual(TEXT("P01 B 전체 HP는 그대로다"), UnitB.CurrentTotalHP, 100);
	TestEqual(TEXT("P01 B AP는 그대로다"), UnitB.CurrentActionPoints, 2);
	TestEqual(TEXT("P01 B 부위 HP는 그대로다"), UnitB.Parts[0].CurrentHP, 50);
	TestEqual(TEXT("P01 첫 번째 적 전체 HP는 그대로다"), EnemyOne.CurrentTotalHP, 60);
	TestEqual(TEXT("P01 첫 번째 적 부위 HP는 그대로다"), EnemyOne.Parts[0].CurrentHP, 30);
	TestEqual(TEXT("P01 두 번째 적 전체 HP는 그대로다"), EnemyTwo.CurrentTotalHP, 40);
	TestEqual(TEXT("P01 두 번째 적 부위 HP는 그대로다"), EnemyTwo.Parts[0].CurrentHP, 20);
	for (const FBattleUnitRuntime* Enemy : {&EnemyOne, &EnemyTwo})
	{
		TestEqual(TEXT("P01 몬스터 AP는 0이다"), Enemy->CurrentActionPoints, 0);
		TestEqual(TEXT("P01 몬스터 최대 AP는 0이다"), Enemy->MaxActionPoints, 0);
	}

	// (4) Definition과 입력 Stage 상태는 변하지 않는다
	TestEqual(TEXT("P01 아군 Definition 최대 전체 HP는 그대로다"), AllyDefinition->MaxTotalHP, 100);
	TestEqual(TEXT("P01 아군 Definition 부위 최대 HP는 그대로다"), AllyDefinition->Parts[0].MaxHP, 50);
	TestEqual(TEXT("P01 첫 번째 몬스터 Definition 최대 전체 HP는 그대로다"), FirstMonsterDefinition->MaxTotalHP, 60);
	TestEqual(TEXT("P01 두 번째 몬스터 Definition 부위 최대 HP는 그대로다"), SecondMonsterDefinition->Parts[0].MaxHP, 20);
	TestEqual(TEXT("P01 입력 Stage 전체 HP는 그대로다"), InputStageA.CurrentTotalHP, 80);
	TestEqual(TEXT("P01 입력 Stage AP는 그대로다"), InputStageA.CurrentActionPoints, 3);
	TestEqual(TEXT("P01 입력 Stage 부위 HP는 그대로다"), InputStageA.Parts[0].CurrentHP, 40);

	// (5) A가 방어 중일 때 적 전체 HP를 0으로 만들어 승리한다
	for (const FGuid& EnemyId : EnemyIds)
	{
		TestTrue(TEXT("P01 적 전체 HP를 0으로 만든다"), Battle->ChangeTotalHP(EnemyId, -1000));
	}
	TestTrue(TEXT("P01 적이 모두 쓰러지면 승리한다"), Battle->EvaluateBattleResult() == EBattleResult::Victory);
	FBattleEndResult EndResult;
	if (!TestTrue(TEXT("P01 전투 종료 결과를 받는다"), Battle->FinishBattle(EndResult)))
	{
		return false;
	}
	const FStageUnitState* EndStateA = EndResult.AllyStates.FindByPredicate([&AllyAId](const FStageUnitState& State)
	{
		return State.UnitInstanceId == AllyAId;
	});
	if (!TestNotNull(TEXT("P01 종료 결과에 A의 Stage 상태가 있다"), EndStateA))
	{
		return false;
	}
	TestEqual(TEXT("P01 종료 결과 아군 Stage 상태는 2개다"), EndResult.AllyStates.Num(), 2);
	TestEqual(TEXT("P01 종료 결과 A 전체 HP는 현재값과 같다"), EndStateA->CurrentTotalHP, UnitA.CurrentTotalHP);
	TestEqual(TEXT("P01 종료 결과 A AP는 현재값과 같다"), EndStateA->CurrentActionPoints, UnitA.CurrentActionPoints);
	if (TestEqual(TEXT("P01 종료 결과 A 부위 수는 현재값과 같다"), EndStateA->Parts.Num(), UnitA.Parts.Num()))
	{
		TestTrue(TEXT("P01 종료 결과 A 부위 ID는 현재값과 같다"), EndStateA->Parts[0].PartId == UnitA.Parts[0].PartId);
		TestEqual(TEXT("P01 종료 결과 A 부위 HP는 현재값과 같다"), EndStateA->Parts[0].CurrentHP, UnitA.Parts[0].CurrentHP);
		TestTrue(TEXT("P01 종료 결과 A 부위 상태는 현재값과 같다"), EndStateA->Parts[0].State == UnitA.Parts[0].State);
	}

	// 반환된 Stage 상태로 새 전투를 시작한다. 값은 복원되고 방어는 풀리며 AP는 이전 진입값으로 제한되지 않는다(P06).
	UBattleRuntime* NextBattle = NewObject<UBattleRuntime>();
	if (!TestTrue(TEXT("P01 반환된 Stage 상태로 새 전투를 시작한다"),
		NextBattle->StartBattle({MakeAllyInput(AllyAId, *EndStateA)}, EnemyInputs, 2)))
	{
		return false;
	}
	FBattleUnitRuntime NextA;
	if (!TestTrue(TEXT("P01 새 전투에서 A를 조회한다"), NextBattle->GetUnitRuntime(AllyAId, NextA)))
	{
		return false;
	}
	TestEqual(TEXT("P01 새 전투 A 전체 HP가 복원된다"), NextA.CurrentTotalHP, 68);
	TestEqual(TEXT("P01 새 전투 A 부위 HP가 복원된다"), NextA.Parts[0].CurrentHP, 30);
	TestEqual(TEXT("P01 새 전투 A AP는 이전 진입 AP 3으로 제한되지 않고 4로 복원된다"), NextA.CurrentActionPoints, 4);
	TestEqual(TEXT("P01 새 전투 A 진입 AP는 복원된 AP다"), NextA.StageEntryActionPoints, 4);
	TestFalse(TEXT("P01 새 전투 A는 방어 중이 아니다"), NextA.bIsGuarding);
	return true;
}
#endif
