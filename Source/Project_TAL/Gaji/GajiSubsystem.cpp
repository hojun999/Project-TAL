#include "Gaji/GajiSubsystem.h"

#include "BattleRuntime.h"

namespace
{
	FGajiNodeDefinition MakeNode(const TCHAR* NodeId, const EGajiPath Path, const EGajiTier Tier,
		const TCHAR* PrerequisiteId, const EGajiEffectType EffectType, const float EffectValue,
		const int32 EffectTriggerCount, const TCHAR* DisplayName, const TCHAR* EffectText, const TCHAR* ConditionText)
	{
		FGajiNodeDefinition Node;
		Node.NodeId = FName(NodeId);
		Node.Path = Path;
		Node.Tier = Tier;
		if (PrerequisiteId)
		{
			Node.PrerequisiteNodeIds.Add(FName(PrerequisiteId));
		}
		Node.EffectType = EffectType;
		Node.EffectValue = EffectValue;
		Node.EffectTriggerCount = EffectTriggerCount;
		Node.DisplayName = FText::FromString(DisplayName);
		Node.EffectText = FText::FromString(EffectText);
		Node.ConditionText = FText::FromString(ConditionText);
		return Node;
	}

	// 계수: GDD-009 첫 시험값. 이름·문구: GDD-015 02절 초안(임시값). MJ_ROOT ID·이름도 임시값.
	const TArray<FGajiNodeDefinition>& GetNodeTable()
	{
		static const TArray<FGajiNodeDefinition> Nodes = {
			MakeNode(TEXT("MJ_ROOT"), EGajiPath::None, EGajiTier::Root, nullptr,
				EGajiEffectType::None, 0.0f, 0, TEXT("뿌리"), TEXT(""), TEXT("")),
			MakeNode(TEXT("MJ_FOCUS_LEAF"), EGajiPath::Focus, EGajiTier::Leaf, nullptr,
				EGajiEffectType::Defense, 5.0f, 0, TEXT("굳은잎"), TEXT("방어력 +5"), TEXT("항상")),
			MakeNode(TEXT("MJ_FOCUS_FRUIT"), EGajiPath::Focus, EGajiTier::Fruit, TEXT("MJ_FOCUS_LEAF"),
				EGajiEffectType::AccuracySamePart, 5.0f, 0, TEXT("겨눔열매"), TEXT("주 부위 직접 타격 명중 +5"),
				TEXT("같은 적의 같은 부위에 직접 명중한 다음 행동부터")),
			MakeNode(TEXT("MJ_FOCUS_FLOWER"), EGajiPath::Focus, EGajiTier::Flower, TEXT("MJ_FOCUS_FRUIT"),
				EGajiEffectType::FocusBloom, 2.0f, 3, TEXT("외견꽃"),
				TEXT("주 부위의 직접 타격 강화. 손상 전에는 타격 파괴 누적 2배, 손상 후에는 번지는 피해 2배"),
				TEXT("같은 부위에 직접 명중한 행동이 3번째가 되면 발동. 발동 후 다시 쌓음")),
			MakeNode(TEXT("MJ_SWITCH_LEAF"), EGajiPath::Switch, EGajiTier::Leaf, nullptr,
				EGajiEffectType::Speed, 1.0f, 0, TEXT("바람잎"), TEXT("속도 +1"), TEXT("항상")),
			MakeNode(TEXT("MJ_SWITCH_FRUIT"), EGajiPath::Switch, EGajiTier::Fruit, TEXT("MJ_SWITCH_LEAF"),
				EGajiEffectType::AccuracyPartSwitch, 5.0f, 0, TEXT("갈래열매"), TEXT("주 부위 직접 타격 명중 +5"),
				TEXT("전투 첫 공격, 또는 직전 공격과 다른 적·부위를 공격할 때")),
			MakeNode(TEXT("MJ_SWITCH_FLOWER"), EGajiPath::Switch, EGajiTier::Flower, TEXT("MJ_SWITCH_FRUIT"),
				EGajiEffectType::SwitchBloom, 1.4f, 0, TEXT("흩날림꽃"), TEXT("주 부위 타격 파괴 누적 1.4배"),
				TEXT("전투 첫 공격, 또는 직전 공격과 다른 적·부위를 공격할 때")),
		};
		return Nodes;
	}
}

TArray<FGajiNodeDefinition> UGajiSubsystem::GetNodeDefinitions()
{
	return GetNodeTable();
}

const FGajiNodeDefinition* UGajiSubsystem::FindNodeDefinition(const FName NodeId)
{
	return GetNodeTable().FindByPredicate([NodeId](const FGajiNodeDefinition& Node) { return Node.NodeId == NodeId; });
}

EGajiFailure UGajiSubsystem::CanLearn(const FName NodeId) const
{
	const FGajiNodeDefinition* Node = FindNodeDefinition(NodeId);
	if (!Node)
	{
		return EGajiFailure::UnknownNode;
	}
	if (Node->Tier == EGajiTier::Root)
	{
		return EGajiFailure::NotLearnable;
	}
	if (IsBattleInProgress())
	{
		return EGajiFailure::InBattle;
	}
	if (LearnedNodeIds.Contains(NodeId))
	{
		return EGajiFailure::AlreadyLearned;
	}
	// 배타는 따로 저장하지 않는다. 다른 경로 노드를 하나라도 가지면 잠긴다.
	for (const FName LearnedId : LearnedNodeIds)
	{
		const FGajiNodeDefinition* Learned = FindNodeDefinition(LearnedId);
		if (Learned && Learned->Path != Node->Path)
		{
			return EGajiFailure::PathLocked;
		}
	}
	for (const FName PrerequisiteId : Node->PrerequisiteNodeIds)
	{
		if (!LearnedNodeIds.Contains(PrerequisiteId))
		{
			return EGajiFailure::PrerequisiteMissing;
		}
	}
	return EGajiFailure::None;
}

EGajiFailure UGajiSubsystem::TryLearn(const FName NodeId)
{
	const EGajiFailure Failure = CanLearn(NodeId);
	if (Failure == EGajiFailure::None)
	{
		LearnedNodeIds.Add(NodeId);
	}
	return Failure;
}

EGajiFailure UGajiSubsystem::ResetAll()
{
	if (IsBattleInProgress())
	{
		return EGajiFailure::InBattle;
	}
	LearnedNodeIds.Reset();
	return EGajiFailure::None;
}

bool UGajiSubsystem::IsLearned(const FName NodeId) const
{
	return LearnedNodeIds.Contains(NodeId);
}

TArray<FName> UGajiSubsystem::GetLearnedNodeIds() const
{
	return LearnedNodeIds;
}

FGajiCombatEffects UGajiSubsystem::GetCombatEffects() const
{
	FGajiCombatEffects Effects;
	for (const FName NodeId : LearnedNodeIds)
	{
		const FGajiNodeDefinition* Node = FindNodeDefinition(NodeId);
		if (!Node)
		{
			continue;
		}
		switch (Node->EffectType)
		{
		case EGajiEffectType::Defense:
			Effects.FocusDefenseBonus = FMath::RoundToInt(Node->EffectValue);
			break;
		case EGajiEffectType::Speed:
			Effects.SwitchSpeedBonus = FMath::RoundToInt(Node->EffectValue);
			break;
		case EGajiEffectType::AccuracySamePart:
			Effects.FocusAccuracyBonus = FMath::RoundToInt(Node->EffectValue);
			break;
		case EGajiEffectType::FocusBloom:
			Effects.FocusBloomPercent = FMath::RoundToInt(Node->EffectValue * 100.0f);
			Effects.FocusBloomTriggerCount = Node->EffectTriggerCount;
			break;
		case EGajiEffectType::AccuracyPartSwitch:
			Effects.SwitchAccuracyBonus = FMath::RoundToInt(Node->EffectValue);
			break;
		case EGajiEffectType::SwitchBloom:
			Effects.SwitchBloomPercent = FMath::RoundToInt(Node->EffectValue * 100.0f);
			break;
		default:
			break;
		}
	}
	return Effects;
}

void UGajiSubsystem::SetActiveBattle(UBattleRuntime* Runtime)
{
	ActiveBattle = Runtime;
}

bool UGajiSubsystem::IsBattleInProgress() const
{
	const UBattleRuntime* Battle = ActiveBattle.Get();
	return Battle && Battle->GetBattlePhase() == EBattlePhase::InProgress;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/GameInstance.h"
#include "Equipment/PartyEquipmentState.h"
#include "UnitDefinition.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGajiNodeDefinitionTest, "ProjectTAL.P48.GajiNodeDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGajiNodeDefinitionTest::RunTest(const FString& Parameters)
{
	const TArray<FGajiNodeDefinition> Nodes = UGajiSubsystem::GetNodeDefinitions();
	if (!TestEqual(TEXT("P48 노드는 7개다"), Nodes.Num(), 7))
	{
		return false;
	}

	TSet<FName> Ids;
	for (const FGajiNodeDefinition& Node : Nodes)
	{
		bool bAlreadyInSet = false;
		Ids.Add(Node.NodeId, &bAlreadyInSet);
		TestFalse(FString::Printf(TEXT("P48 %s ID가 중복되지 않는다"), *Node.NodeId.ToString()), bAlreadyInSet);
		for (const FName PrerequisiteId : Node.PrerequisiteNodeIds)
		{
			const FGajiNodeDefinition* Prerequisite = UGajiSubsystem::FindNodeDefinition(PrerequisiteId);
			TestTrue(FString::Printf(TEXT("P48 %s 선행이 같은 경로 안에 있다"), *Node.NodeId.ToString()),
				Prerequisite && Prerequisite->Path == Node.Path);
		}
	}

	for (const EGajiPath Path : {EGajiPath::Focus, EGajiPath::Switch})
	{
		for (const EGajiTier Tier : {EGajiTier::Leaf, EGajiTier::Fruit, EGajiTier::Flower})
		{
			const int32 Count = Nodes.FilterByPredicate([Path, Tier](const FGajiNodeDefinition& Node)
				{ return Node.Path == Path && Node.Tier == Tier; }).Num();
			TestEqual(FString::Printf(TEXT("P48 경로 %d 단계 %d 노드는 1개다"), static_cast<int32>(Path), static_cast<int32>(Tier)),
				Count, 1);
		}
	}

	struct FExpected
	{
		const TCHAR* Id;
		EGajiPath Path;
		EGajiTier Tier;
		const TCHAR* PrerequisiteId;
		EGajiEffectType Effect;
		float Value;
		int32 Trigger;
		const TCHAR* Name;
	};
	const FExpected Expected[] = {
		{TEXT("MJ_ROOT"), EGajiPath::None, EGajiTier::Root, nullptr, EGajiEffectType::None, 0.0f, 0, TEXT("뿌리")},
		{TEXT("MJ_FOCUS_LEAF"), EGajiPath::Focus, EGajiTier::Leaf, nullptr, EGajiEffectType::Defense, 5.0f, 0, TEXT("굳은잎")},
		{TEXT("MJ_FOCUS_FRUIT"), EGajiPath::Focus, EGajiTier::Fruit, TEXT("MJ_FOCUS_LEAF"), EGajiEffectType::AccuracySamePart, 5.0f, 0, TEXT("겨눔열매")},
		{TEXT("MJ_FOCUS_FLOWER"), EGajiPath::Focus, EGajiTier::Flower, TEXT("MJ_FOCUS_FRUIT"), EGajiEffectType::FocusBloom, 2.0f, 3, TEXT("외견꽃")},
		{TEXT("MJ_SWITCH_LEAF"), EGajiPath::Switch, EGajiTier::Leaf, nullptr, EGajiEffectType::Speed, 1.0f, 0, TEXT("바람잎")},
		{TEXT("MJ_SWITCH_FRUIT"), EGajiPath::Switch, EGajiTier::Fruit, TEXT("MJ_SWITCH_LEAF"), EGajiEffectType::AccuracyPartSwitch, 5.0f, 0, TEXT("갈래열매")},
		{TEXT("MJ_SWITCH_FLOWER"), EGajiPath::Switch, EGajiTier::Flower, TEXT("MJ_SWITCH_FRUIT"), EGajiEffectType::SwitchBloom, 1.4f, 0, TEXT("흩날림꽃")},
	};
	for (const FExpected& Row : Expected)
	{
		const FGajiNodeDefinition* Node = UGajiSubsystem::FindNodeDefinition(FName(Row.Id));
		if (!TestNotNull(FString::Printf(TEXT("P48 %s 노드가 있다"), Row.Id), Node))
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("P48 %s 경로"), Row.Id), Node->Path, Row.Path);
		TestEqual(FString::Printf(TEXT("P48 %s 단계"), Row.Id), Node->Tier, Row.Tier);
		TestEqual(FString::Printf(TEXT("P48 %s 선행"), Row.Id), Node->PrerequisiteNodeIds,
			Row.PrerequisiteId ? TArray<FName>{FName(Row.PrerequisiteId)} : TArray<FName>());
		TestEqual(FString::Printf(TEXT("P48 %s 효과 종류"), Row.Id), Node->EffectType, Row.Effect);
		TestEqual(FString::Printf(TEXT("P48 %s 효과 값"), Row.Id), Node->EffectValue, Row.Value);
		TestEqual(FString::Printf(TEXT("P48 %s 발동 횟수"), Row.Id), Node->EffectTriggerCount, Row.Trigger);
		TestEqual(FString::Printf(TEXT("P48 %s 이름"), Row.Id), Node->DisplayName.ToString(), FString(Row.Name));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGajiLearnFlowTest, "ProjectTAL.P48.GajiLearnFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGajiLearnFlowTest::RunTest(const FString& Parameters)
{
	const FName Root(TEXT("MJ_ROOT"));
	const FName FocusLeaf(TEXT("MJ_FOCUS_LEAF"));
	const FName FocusFruit(TEXT("MJ_FOCUS_FRUIT"));
	const FName FocusFlower(TEXT("MJ_FOCUS_FLOWER"));
	const FName SwitchLeaf(TEXT("MJ_SWITCH_LEAF"));
	const FName SwitchFruit(TEXT("MJ_SWITCH_FRUIT"));
	const FName SwitchFlower(TEXT("MJ_SWITCH_FLOWER"));
	const TArray<FName> FocusNodes = {FocusLeaf, FocusFruit, FocusFlower};
	const TArray<FName> SwitchNodes = {SwitchLeaf, SwitchFruit, SwitchFlower};

	UGajiSubsystem* Gaji = NewObject<UGajiSubsystem>(NewObject<UGameInstance>());

	// P02 방식: 아군 1명·적 1마리로 실제 전투를 시작한다. 실패하면 nullptr.
	const auto MakeUnit = [](const FName PartId, const bool bUsesActionPoints)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = 100;
		Unit->Speed = bUsesActionPoints ? 100.0f : 0.0f;
		Unit->bUsesActionPoints = bUsesActionPoints;
		Unit->MaxActionPoints = bUsesActionPoints ? 10 : 0;
		Unit->InitialActionPoints = bUsesActionPoints ? 2 : 0;
		FPartDefinition Part;
		Part.PartId = PartId;
		Part.DisplayName = FText::FromName(PartId);
		Part.MaxHP = 50;
		Unit->Parts.Add(Part);
		Unit->InitialTargetPartId = PartId;
		return Unit;
	};
	UUnitDefinition* AllyDefinition = MakeUnit(TEXT("Body"), true);
	UUnitDefinition* EnemyDefinition = MakeUnit(TEXT("Head"), false);
	const auto StartBattle = [&]() -> UBattleRuntime*
	{
		UBattleRuntime* Battle = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Battle);
		FBattleParticipantInput AllyInput;
		AllyInput.Definition = AllyDefinition;
		AllyInput.PartyEquipmentState = Party;
		AllyInput.CharacterId = FGuid::NewGuid();
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = EnemyDefinition;
		if (!Party->RegisterCharacter(AllyInput.CharacterId, AllyDefinition) || !Battle->StartBattle({AllyInput}, {EnemyInput}, 1))
		{
			AddError(TEXT("P48 전투 시작 실패"));
			return nullptr;
		}
		return Battle;
	};
	// 아군 장비 상태 없이 시작해 StartBattle이 실제로 false를 돌려준 Runtime.
	const auto StartFailedBattle = [&]() -> UBattleRuntime*
	{
		UBattleRuntime* Battle = NewObject<UBattleRuntime>();
		FBattleParticipantInput AllyInput;
		AllyInput.Definition = AllyDefinition;
		AllyInput.CharacterId = FGuid::NewGuid();
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = EnemyDefinition;
		TestFalse(TEXT("P48 장비 상태 없는 전투 시작은 실패한다"), Battle->StartBattle({AllyInput}, {EnemyInput}, 1));
		return Battle;
	};
	const auto EndBattleByVictory = [&](UBattleRuntime* Battle)
	{
		TArray<FGuid> EnemyIds;
		Battle->GetUnitInstanceIds(EBattleSide::Enemy, EnemyIds);
		TestTrue(TEXT("P48 적 전체 HP를 0으로 만든다"), EnemyIds.Num() == 1 && Battle->ChangeTotalHP(EnemyIds[0], -1000));
		TestEqual(TEXT("P48 적 전멸 후 결과는 Victory다"), Battle->EvaluateBattleResult(), EBattleResult::Victory);
	};

	// 추가: 뿌리와 없는 ID
	TestEqual(TEXT("P48 뿌리는 NotLearnable"), Gaji->TryLearn(Root), EGajiFailure::NotLearnable);
	TestEqual(TEXT("P48 없는 ID는 UnknownNode"), Gaji->TryLearn(TEXT("MJ_NOT_EXIST")), EGajiFailure::UnknownNode);

	// TC-01 빈 상태에서 집중 열매는 선행 부족
	TestEqual(TEXT("P48 TC-01 빈 상태 집중 열매는 PrerequisiteMissing"), Gaji->TryLearn(FocusFruit), EGajiFailure::PrerequisiteMissing);
	TestEqual(TEXT("P48 TC-01 습득 목록은 비어 있다"), Gaji->GetLearnedNodeIds().Num(), 0);

	// TC-02 집중 잎 습득 후 전환 3개 잠김
	TestEqual(TEXT("P48 TC-02 집중 잎 습득"), Gaji->TryLearn(FocusLeaf), EGajiFailure::None);
	for (const FName NodeId : SwitchNodes)
	{
		TestEqual(FString::Printf(TEXT("P48 TC-02 %s는 PathLocked"), *NodeId.ToString()), Gaji->CanLearn(NodeId), EGajiFailure::PathLocked);
	}
	// TC-03
	TestEqual(TEXT("P48 TC-03 전환 잎 습득은 PathLocked"), Gaji->TryLearn(SwitchLeaf), EGajiFailure::PathLocked);
	// TC-04
	TestEqual(TEXT("P48 TC-04 집중 잎 다시 습득은 AlreadyLearned"), Gaji->TryLearn(FocusLeaf), EGajiFailure::AlreadyLearned);
	TestEqual(TEXT("P48 TC-04 목록 그대로"), Gaji->GetLearnedNodeIds(), TArray<FName>{FocusLeaf});
	// 추가: 잎만 있을 때 꽃은 선행 부족
	TestEqual(TEXT("P48 잎만 있을 때 집중 꽃은 PrerequisiteMissing"), Gaji->TryLearn(FocusFlower), EGajiFailure::PrerequisiteMissing);
	// TC-05
	TestEqual(TEXT("P48 TC-05 집중 열매 습득"), Gaji->TryLearn(FocusFruit), EGajiFailure::None);
	TestEqual(TEXT("P48 TC-05 집중 꽃 습득"), Gaji->TryLearn(FocusFlower), EGajiFailure::None);
	TestEqual(TEXT("P48 TC-05 습득 3개"), Gaji->GetLearnedNodeIds(), FocusNodes);

	// TC-06 전투 중에는 습득·초기화 거절
	UBattleRuntime* Battle = StartBattle();
	if (!Battle)
	{
		return false;
	}
	TestFalse(TEXT("P48 TC-06 등록 전에는 전투 중이 아니다"), Gaji->IsBattleInProgress());
	Gaji->SetActiveBattle(Battle);
	TestTrue(TEXT("P48 TC-06 등록 후 전투 중이다"), Gaji->IsBattleInProgress());
	TestEqual(TEXT("P48 TC-06 전투 중 습득한 노드도 InBattle"), Gaji->TryLearn(FocusLeaf), EGajiFailure::InBattle);
	TestEqual(TEXT("P48 TC-06 전투 중 전환 잎 습득은 InBattle"), Gaji->TryLearn(SwitchLeaf), EGajiFailure::InBattle);
	TestEqual(TEXT("P48 TC-06 전투 중 CanLearn은 InBattle"), Gaji->CanLearn(SwitchLeaf), EGajiFailure::InBattle);
	TestEqual(TEXT("P48 TC-06 전투 중 초기화는 InBattle"), Gaji->ResetAll(), EGajiFailure::InBattle);
	TestEqual(TEXT("P48 TC-06 전투 중에도 뿌리는 NotLearnable"), Gaji->TryLearn(Root), EGajiFailure::NotLearnable);
	TestEqual(TEXT("P48 TC-06 목록 3개 유지"), Gaji->GetLearnedNodeIds(), FocusNodes);

	// TC-10 전투 종료 후 해제, 새 전투에도 목록 유지
	EndBattleByVictory(Battle);
	TestFalse(TEXT("P48 TC-10 전투 종료 후 전투 중이 아니다"), Gaji->IsBattleInProgress());
	TestEqual(TEXT("P48 TC-10 전투 종료 후 목록 유지"), Gaji->GetLearnedNodeIds(), FocusNodes);
	UBattleRuntime* NextBattle = StartBattle();
	if (!NextBattle)
	{
		return false;
	}
	Gaji->SetActiveBattle(NextBattle);
	TestTrue(TEXT("P48 TC-10 새 전투 등록 후 전투 중이다"), Gaji->IsBattleInProgress());
	TestEqual(TEXT("P48 TC-10 새 전투 중 초기화는 InBattle"), Gaji->ResetAll(), EGajiFailure::InBattle);
	TestEqual(TEXT("P48 TC-10 새 전투에도 목록 유지"), Gaji->GetLearnedNodeIds(), FocusNodes);
	EndBattleByVictory(NextBattle);
	TestFalse(TEXT("P48 TC-10 새 전투 종료 후 전투 중이 아니다"), Gaji->IsBattleInProgress());

	// TC-07 전체 초기화
	TestEqual(TEXT("P48 TC-07 초기화 성공"), Gaji->ResetAll(), EGajiFailure::None);
	for (const FName NodeId : FocusNodes)
	{
		TestFalse(FString::Printf(TEXT("P48 TC-07 %s 미습득"), *NodeId.ToString()), Gaji->IsLearned(NodeId));
	}
	TestEqual(TEXT("P48 TC-07 집중 잎 습득 가능"), Gaji->CanLearn(FocusLeaf), EGajiFailure::None);
	TestEqual(TEXT("P48 TC-07 전환 잎 습득 가능"), Gaji->CanLearn(SwitchLeaf), EGajiFailure::None);

	// 설계 변경 1: BP는 StartBattle 성공 여부와 관계없이 등록한다. 시작에 실패한 Runtime은 전투 밖이다.
	Gaji->SetActiveBattle(StartFailedBattle());
	TestFalse(TEXT("P48 시작 실패 Runtime 등록 후 전투 중이 아니다"), Gaji->IsBattleInProgress());
	TestEqual(TEXT("P48 시작 실패 Runtime 등록 후 습득 가능"), Gaji->TryLearn(FocusLeaf), EGajiFailure::None);
	TestEqual(TEXT("P48 시작 실패 Runtime 등록 후 초기화 가능"), Gaji->ResetAll(), EGajiFailure::None);
	// 등록 교체 고정: 진행 중 A 위에 실패한 B를 등록하면 전투 밖이 된다.
	UBattleRuntime* RunningBattle = StartBattle();
	if (!RunningBattle)
	{
		return false;
	}
	Gaji->SetActiveBattle(RunningBattle);
	TestTrue(TEXT("P48 진행 중 A 등록 후 전투 중이다"), Gaji->IsBattleInProgress());
	Gaji->SetActiveBattle(StartFailedBattle());
	TestFalse(TEXT("P48 실패한 B로 교체하면 전투 중이 아니다"), Gaji->IsBattleInProgress());
	TestEqual(TEXT("P48 교체 후에도 목록은 비어 있다"), Gaji->GetLearnedNodeIds().Num(), 0);

	// TC-08 초기화 후 반대 경로
	TestEqual(TEXT("P48 TC-08 잎 전 전환 열매는 PrerequisiteMissing"), Gaji->CanLearn(SwitchFruit), EGajiFailure::PrerequisiteMissing);
	TestEqual(TEXT("P48 TC-08 전환 잎 습득"), Gaji->TryLearn(SwitchLeaf), EGajiFailure::None);
	for (const FName NodeId : FocusNodes)
	{
		TestEqual(FString::Printf(TEXT("P48 TC-08 %s는 PathLocked"), *NodeId.ToString()), Gaji->CanLearn(NodeId), EGajiFailure::PathLocked);
	}
	TestEqual(TEXT("P48 TC-08 열매 전 전환 꽃은 PrerequisiteMissing"), Gaji->TryLearn(SwitchFlower), EGajiFailure::PrerequisiteMissing);
	TestEqual(TEXT("P48 TC-08 전환 열매 습득"), Gaji->TryLearn(SwitchFruit), EGajiFailure::None);
	TestEqual(TEXT("P48 TC-08 전환 꽃 습득"), Gaji->TryLearn(SwitchFlower), EGajiFailure::None);
	TestEqual(TEXT("P48 TC-08 전환 3개"), Gaji->GetLearnedNodeIds(), SwitchNodes);

	// TC-09 습득·중복·초기화 10회 반복
	for (int32 Round = 0; Round < 10; ++Round)
	{
		const TArray<FName>& PathNodes = Round % 2 == 0 ? FocusNodes : SwitchNodes;
		TestEqual(FString::Printf(TEXT("P48 TC-09 %d회 초기화"), Round), Gaji->ResetAll(), EGajiFailure::None);
		TestEqual(FString::Printf(TEXT("P48 TC-09 %d회 초기화 후 빈 목록"), Round), Gaji->GetLearnedNodeIds().Num(), 0);
		TArray<FName> ExpectedIds;
		for (const FName NodeId : PathNodes)
		{
			TestEqual(FString::Printf(TEXT("P48 TC-09 %d회 %s 습득"), Round, *NodeId.ToString()), Gaji->TryLearn(NodeId), EGajiFailure::None);
			ExpectedIds.Add(NodeId);
			TestEqual(FString::Printf(TEXT("P48 TC-09 %d회 %s 습득 후 목록"), Round, *NodeId.ToString()), Gaji->GetLearnedNodeIds(), ExpectedIds);
		}
		TestEqual(FString::Printf(TEXT("P48 TC-09 %d회 중복 습득"), Round), Gaji->TryLearn(PathNodes[0]), EGajiFailure::AlreadyLearned);
		TestEqual(FString::Printf(TEXT("P48 TC-09 %d회 중복 후 목록"), Round), Gaji->GetLearnedNodeIds(), ExpectedIds);
	}

	// TC-11 새 GameInstance의 서브시스템은 빈 목록, 저장 속성 없음
	TestTrue(TEXT("P48 TC-11 첫 서브시스템은 습득 상태다"), Gaji->GetLearnedNodeIds().Num() > 0);
	const UGajiSubsystem* Restarted = NewObject<UGajiSubsystem>(NewObject<UGameInstance>());
	TestEqual(TEXT("P48 TC-11 새 서브시스템은 빈 목록"), Restarted->GetLearnedNodeIds().Num(), 0);
	for (TFieldIterator<FProperty> It(UGajiSubsystem::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		TestFalse(FString::Printf(TEXT("P48 TC-11 %s는 저장 속성이 아니다"), *It->GetName()),
			It->HasAnyPropertyFlags(CPF_Config | CPF_SaveGame));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGajiCombatEffectsBuildTest, "ProjectTAL.P67.GajiCombatEffectsBuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGajiCombatEffectsBuildTest::RunTest(const FString& Parameters)
{
	const FName FocusLeaf(TEXT("MJ_FOCUS_LEAF"));
	const FName FocusFruit(TEXT("MJ_FOCUS_FRUIT"));
	const FName FocusFlower(TEXT("MJ_FOCUS_FLOWER"));
	const FName SwitchLeaf(TEXT("MJ_SWITCH_LEAF"));
	const FName SwitchFruit(TEXT("MJ_SWITCH_FRUIT"));
	const FName SwitchFlower(TEXT("MJ_SWITCH_FLOWER"));
	UGajiSubsystem* Gaji = NewObject<UGajiSubsystem>(NewObject<UGameInstance>());

	const auto Text = [](const FGajiCombatEffects& Effects)
	{
		return FString::Printf(TEXT("방어%d 속도%d 집중명중%d 집중꽃%d/%d 전환명중%d 전환꽃%d"),
			Effects.FocusDefenseBonus, Effects.SwitchSpeedBonus, Effects.FocusAccuracyBonus,
			Effects.FocusBloomPercent, Effects.FocusBloomTriggerCount, Effects.SwitchAccuracyBonus,
			Effects.SwitchBloomPercent);
	};
	const auto Make = [](const int32 Defense, const int32 Speed, const int32 FocusAccuracy, const int32 FocusBloom,
		const int32 FocusTrigger, const int32 SwitchAccuracy, const int32 SwitchBloom)
	{
		FGajiCombatEffects Effects;
		Effects.FocusDefenseBonus = Defense;
		Effects.SwitchSpeedBonus = Speed;
		Effects.FocusAccuracyBonus = FocusAccuracy;
		Effects.FocusBloomPercent = FocusBloom;
		Effects.FocusBloomTriggerCount = FocusTrigger;
		Effects.SwitchAccuracyBonus = SwitchAccuracy;
		Effects.SwitchBloomPercent = SwitchBloom;
		return Effects;
	};
	// P48 틀: 아군(속도 100) 1명·적 1마리. 변환값을 아군 입력에 넣어 실제로 시작한다.
	const auto MakeUnit = [](const FName PartId, const bool bUsesActionPoints)
	{
		UUnitDefinition* Unit = NewObject<UUnitDefinition>();
		Unit->MaxTotalHP = 100;
		Unit->Speed = bUsesActionPoints ? 100.0f : 0.0f;
		Unit->bUsesActionPoints = bUsesActionPoints;
		Unit->MaxActionPoints = bUsesActionPoints ? 10 : 0;
		Unit->InitialActionPoints = bUsesActionPoints ? 2 : 0;
		FPartDefinition Part;
		Part.PartId = PartId;
		Part.DisplayName = FText::FromName(PartId);
		Part.MaxHP = 50;
		Unit->Parts.Add(Part);
		Unit->InitialTargetPartId = PartId;
		return Unit;
	};
	UUnitDefinition* AllyDefinition = MakeUnit(TEXT("Body"), true);
	UUnitDefinition* EnemyDefinition = MakeUnit(TEXT("Head"), false);
	const auto CheckStage = [&](const TCHAR* Label, const FGajiCombatEffects& Expected, const float ExpectedBaseSpeed)
	{
		const FGajiCombatEffects Effects = Gaji->GetCombatEffects();
		TestEqual(FString::Printf(TEXT("P67 %s 변환값"), Label), Text(Effects), Text(Expected));
		UBattleRuntime* Battle = NewObject<UBattleRuntime>();
		UPartyEquipmentState* Party = NewObject<UPartyEquipmentState>(Battle);
		FBattleParticipantInput AllyInput;
		AllyInput.Definition = AllyDefinition;
		AllyInput.PartyEquipmentState = Party;
		AllyInput.CharacterId = FGuid::NewGuid();
		AllyInput.GajiEffects = Effects;
		FBattleParticipantInput EnemyInput;
		EnemyInput.Definition = EnemyDefinition;
		if (!TestTrue(FString::Printf(TEXT("P67 %s 전투 시작"), Label),
			Party->RegisterCharacter(AllyInput.CharacterId, AllyDefinition) && Battle->StartBattle({AllyInput}, {EnemyInput}, 1)))
		{
			return;
		}
		FBattleUnitRuntime Ally;
		FBattleUnitRuntime Enemy;
		Battle->GetUnitRuntime(Battle->GetAllies()[0].UnitInstanceId, Ally);
		Battle->GetUnitRuntime(Battle->GetEnemies()[0].UnitInstanceId, Enemy);
		TestEqual(FString::Printf(TEXT("P67 %s 아군 복사값"), Label), Text(Ally.GajiEffects), Text(Expected));
		TestEqual(FString::Printf(TEXT("P67 %s 적 효과 없음"), Label), Text(Enemy.GajiEffects), Text(FGajiCombatEffects()));
		FBattleRoundState View;
		FGuid CurrentId;
		const FRoundOrderEntry* Entry = Battle->GetCurrentRoundView(View, CurrentId)
			? View.OrderedEntries.FindByPredicate([&Ally](const FRoundOrderEntry& Item) { return Item.UnitInstanceId == Ally.UnitInstanceId; })
			: nullptr;
		if (TestNotNull(FString::Printf(TEXT("P67 %s 라운드 항목"), Label), Entry))
		{
			TestEqual(FString::Printf(TEXT("P67 %s 아군 기본 속도"), Label), Entry->BaseSpeed, ExpectedBaseSpeed);
		}
	};

	// 습득 단계별 (TC-반영 습득 단계 표)
	CheckStage(TEXT("미습득"), Make(0, 0, 0, 0, 0, 0, 0), 100.0f);
	TestEqual(TEXT("P67 집중 잎 습득"), Gaji->TryLearn(FocusLeaf), EGajiFailure::None);
	CheckStage(TEXT("집중 잎"), Make(5, 0, 0, 0, 0, 0, 0), 100.0f);
	TestEqual(TEXT("P67 집중 열매 습득"), Gaji->TryLearn(FocusFruit), EGajiFailure::None);
	CheckStage(TEXT("집중 열매"), Make(5, 0, 5, 0, 0, 0, 0), 100.0f);
	TestEqual(TEXT("P67 집중 꽃 습득"), Gaji->TryLearn(FocusFlower), EGajiFailure::None);
	CheckStage(TEXT("집중 꽃"), Make(5, 0, 5, 200, 3, 0, 0), 100.0f);

	// TC-08: 전체 초기화 뒤 모두 0
	TestEqual(TEXT("P67 TC08 초기화"), Gaji->ResetAll(), EGajiFailure::None);
	CheckStage(TEXT("TC08 초기화 뒤"), Make(0, 0, 0, 0, 0, 0, 0), 100.0f);

	// TC-03: 같은 잎 3번 습득 시도 → 방어 5(10 아님)
	TestEqual(TEXT("P67 TC03 1번째 습득"), Gaji->TryLearn(FocusLeaf), EGajiFailure::None);
	TestEqual(TEXT("P67 TC03 2번째 중복"), Gaji->TryLearn(FocusLeaf), EGajiFailure::AlreadyLearned);
	TestEqual(TEXT("P67 TC03 3번째 중복"), Gaji->TryLearn(FocusLeaf), EGajiFailure::AlreadyLearned);
	CheckStage(TEXT("TC03 잎 3번"), Make(5, 0, 0, 0, 0, 0, 0), 100.0f);

	// 전환 경로 단계별
	TestEqual(TEXT("P67 전환 전 초기화"), Gaji->ResetAll(), EGajiFailure::None);
	TestEqual(TEXT("P67 전환 잎 습득"), Gaji->TryLearn(SwitchLeaf), EGajiFailure::None);
	CheckStage(TEXT("전환 잎"), Make(0, 1, 0, 0, 0, 0, 0), 101.0f);
	TestEqual(TEXT("P67 전환 열매 습득"), Gaji->TryLearn(SwitchFruit), EGajiFailure::None);
	CheckStage(TEXT("전환 열매"), Make(0, 1, 0, 0, 0, 5, 0), 101.0f);
	TestEqual(TEXT("P67 전환 꽃 습득"), Gaji->TryLearn(SwitchFlower), EGajiFailure::None);
	CheckStage(TEXT("전환 꽃"), Make(0, 1, 0, 0, 0, 5, 140), 101.0f);

	// TC-09: 초기화·재습득 10회(경로와 습득 개수를 바꿔 가며). 마지막 9회째는 전환 잎 1개만.
	const TArray<FName> FocusNodes = {FocusLeaf, FocusFruit, FocusFlower};
	const TArray<FName> SwitchNodes = {SwitchLeaf, SwitchFruit, SwitchFlower};
	for (int32 Round = 0; Round < 10; ++Round)
	{
		const TArray<FName>& PathNodes = Round % 2 == 0 ? FocusNodes : SwitchNodes;
		TestEqual(FString::Printf(TEXT("P67 TC09 %d회 초기화"), Round), Gaji->ResetAll(), EGajiFailure::None);
		for (int32 Index = 0; Index <= Round % 3; ++Index)
		{
			TestEqual(FString::Printf(TEXT("P67 TC09 %d회 %s 습득"), Round, *PathNodes[Index].ToString()),
				Gaji->TryLearn(PathNodes[Index]), EGajiFailure::None);
		}
		TestEqual(FString::Printf(TEXT("P67 TC09 %d회 중복"), Round), Gaji->TryLearn(PathNodes[0]), EGajiFailure::AlreadyLearned);
	}
	CheckStage(TEXT("TC09 10회 뒤"), Make(0, 1, 0, 0, 0, 0, 0), 101.0f);
	return true;
}
#endif
