#if WITH_DEV_AUTOMATION_TESTS

#include "BattleRuntime.h"
#include "Misc/AutomationTest.h"
#include "UnitDefinition.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FBattleRuntimeDataBoundaryTest,
	"ProjectTAL.Battle.Runtime.DataBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBattleRuntimeDataBoundaryTest::RunTest(const FString& Parameters)
{
	UUnitDefinition* PlayerDefinition = NewObject<UUnitDefinition>();
	PlayerDefinition->MaxTotalHP = 100;
	PlayerDefinition->Speed = 12.0f;
	PlayerDefinition->bUsesActionPoints = true;
	PlayerDefinition->MaxActionPoints = 5;

	FPartDefinition BodyDefinition;
	BodyDefinition.PartId = TEXT("Body");
	BodyDefinition.MaxHP = 50;
	BodyDefinition.bCorePart = true;
	PlayerDefinition->Parts.Add(BodyDefinition);

	FDeathConditionDefinition TotalHPCondition;
	TotalHPCondition.Type = EDeathConditionType::TotalHPDepleted;
	PlayerDefinition->DeathConditions.Add(TotalHPCondition);

	FDeathConditionDefinition CorePartCondition;
	CorePartCondition.Type = EDeathConditionType::AnyPartDepleted;
	CorePartCondition.PartIds.Add(TEXT("Body"));
	PlayerDefinition->DeathConditions.Add(CorePartCondition);

	FStageUnitState RestoredStageState;
	RestoredStageState.UnitInstanceId = FGuid::NewGuid();
	RestoredStageState.CurrentTotalHP = 80;
	RestoredStageState.CurrentActionPoints = 3;
	FStagePartState& RestoredBody = RestoredStageState.Parts.AddDefaulted_GetRef();
	RestoredBody.PartId = TEXT("Body");
	RestoredBody.CurrentHP = 40;

	UUnitDefinition* MonsterDefinition = NewObject<UUnitDefinition>();
	MonsterDefinition->MaxTotalHP = 60;
	MonsterDefinition->bUsesActionPoints = false;
	MonsterDefinition->Parts.Add(BodyDefinition);

	UBattleRuntime* Battle = NewObject<UBattleRuntime>();
	const FEquipmentSnapshot EmptySnapshot;
	const FGuid FirstAllyId = Battle->CreateAllyRuntime(PlayerDefinition, RestoredStageState, EmptySnapshot);
	const FGuid SecondAllyId = Battle->CreateAllyRuntime(PlayerDefinition, FStageUnitState(), EmptySnapshot);
	const FGuid EnemyId = Battle->CreateEnemyRuntime(MonsterDefinition, FStageUnitState(), EmptySnapshot);

	TestTrue(TEXT("All runtime IDs are valid"), FirstAllyId.IsValid() && SecondAllyId.IsValid() && EnemyId.IsValid());
	TestNotEqual(TEXT("Units sharing a Definition have different IDs"), FirstAllyId, SecondAllyId);
	TestEqual(TEXT("Two allies are owned"), Battle->GetAllies().Num(), 2);
	TestEqual(TEXT("One enemy is owned"), Battle->GetEnemies().Num(), 1);

	TestTrue(TEXT("Total HP changes through the owner"), Battle->ChangeTotalHP(FirstAllyId, -10));
	TestTrue(TEXT("Part HP changes through the owner"), Battle->ChangePartHP(FirstAllyId, TEXT("Body"), -40));
	TestTrue(TEXT("Action points change through the owner"), Battle->ChangeActionPoints(FirstAllyId, -2));
	TestTrue(TEXT("Guard state changes through the owner"), Battle->SetGuarding(FirstAllyId, true));
	TestTrue(TEXT("Activation state changes through the owner"), Battle->SetActivationComplete(FirstAllyId, true));

	const FBattleUnitRuntime* FirstAlly = Battle->FindUnitRuntime(FirstAllyId);
	const FBattleUnitRuntime* SecondAlly = Battle->FindUnitRuntime(SecondAllyId);
	const FBattleUnitRuntime* Enemy = Battle->FindUnitRuntime(EnemyId);
	if (!TestNotNull(TEXT("First ally can be found"), FirstAlly)
		|| !TestNotNull(TEXT("Second ally can be found"), SecondAlly)
		|| !TestNotNull(TEXT("Enemy can be found"), Enemy))
	{
		return false;
	}

	TestEqual(TEXT("Restored ally keeps and changes total HP"), FirstAlly->CurrentTotalHP, 70);
	TestEqual(TEXT("Restored ally keeps and changes AP"), FirstAlly->CurrentActionPoints, 1);
	TestEqual(TEXT("Second ally total HP is independent"), SecondAlly->CurrentTotalHP, 100);
	TestEqual(TEXT("Second ally AP is independent"), SecondAlly->CurrentActionPoints, 5);
	TestEqual(TEXT("Second ally part HP is independent"), SecondAlly->Parts[0].CurrentHP, 50);
	TestFalse(TEXT("Monster does not use action points"), Battle->ChangeActionPoints(EnemyId, -1));
	TestEqual(TEXT("Monster runtime has zero AP"), Enemy->CurrentActionPoints, 0);
	TestFalse(TEXT("Empty equipment snapshot is accepted"), FirstAlly->EquipmentSnapshot.bIsSet);
	TestTrue(TEXT("Core part depletion kills the unit"), Battle->IsUnitDead(FirstAllyId));

	TestEqual(TEXT("Input Stage total HP remains unchanged"), RestoredStageState.CurrentTotalHP, 80);
	TestEqual(TEXT("Input Stage AP remains unchanged"), RestoredStageState.CurrentActionPoints, 3);
	TestEqual(TEXT("Input Stage part HP remains unchanged"), RestoredStageState.Parts[0].CurrentHP, 40);
	TestEqual(TEXT("Definition total HP remains unchanged"), PlayerDefinition->MaxTotalHP, 100);
	TestEqual(TEXT("Definition part HP remains unchanged"), PlayerDefinition->Parts[0].MaxHP, 50);

	FStageUnitState ExportedStageState;
	TestTrue(TEXT("Stage state can be exported"), Battle->BuildStageUnitState(FirstAllyId, ExportedStageState));
	TestEqual(TEXT("Export contains current total HP"), ExportedStageState.CurrentTotalHP, 70);
	TestEqual(TEXT("Export contains current AP"), ExportedStageState.CurrentActionPoints, 1);
	TestEqual(TEXT("Export contains current part HP"), ExportedStageState.Parts[0].CurrentHP, 0);

	return true;
}

#endif
