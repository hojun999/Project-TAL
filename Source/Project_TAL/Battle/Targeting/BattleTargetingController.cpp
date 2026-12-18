#include "BattleTargetingController.h"
#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Battle/Encounter/BattleEncounterDefinition.h"

FName ResolvePartMove(const TArray<FPartSelectionLayer>& Layers, const FName CurrentPartId,
	const EPartMoveDirection Direction, TFunctionRef<bool(FName)> IsSelectable, TFunctionRef<bool(FName, double&)> GetAnchorX)
{
	int32 Row = INDEX_NONE;
	int32 Column = INDEX_NONE;
	for (int32 Index = 0; Index < Layers.Num() && Row == INDEX_NONE; ++Index)
	{
		Column = Layers[Index].PartIds.IndexOfByKey(CurrentPartId);
		if (Column != INDEX_NONE) Row = Index;
	}
	if (CurrentPartId.IsNone() || Row == INDEX_NONE || !IsSelectable(CurrentPartId)) return NAME_None;
	if (Direction == EPartMoveDirection::Left || Direction == EPartMoveDirection::Right)
	{
		// 절단 부위는 건너뛰고, 끝까지 없으면 유지한다(순환 없음).
		const TArray<FName>& Ids = Layers[Row].PartIds;
		const int32 Step = Direction == EPartMoveDirection::Left ? -1 : 1;
		for (int32 Index = Column + Step; Ids.IsValidIndex(Index); Index += Step)
		{
			if (IsSelectable(Ids[Index])) return Ids[Index];
		}
		return CurrentPartId;
	}
	double CurrentX = 0.0;
	if (!GetAnchorX(CurrentPartId, CurrentX)) return CurrentPartId;
	// 선택 가능한 부위가 있는 첫 계층으로 간다. 유효 계층이 현재 하나뿐이면 찾지 못해 유지된다.
	const int32 Step = Direction == EPartMoveDirection::Up ? -1 : 1;
	for (int32 Index = Row + Step; Layers.IsValidIndex(Index); Index += Step)
	{
		FName Best = NAME_None;
		double BestDistance = 0.0;
		for (const FName Id : Layers[Index].PartIds)
		{
			double X = 0.0;
			if (!IsSelectable(Id)) continue;
			if (!GetAnchorX(Id, X)) return CurrentPartId;
			const double Distance = FMath::Abs(X - CurrentX);
			// 엄격한 비교라 동률이면 배열 앞쪽(왼쪽)이 남는다.
			if (Best.IsNone() || Distance < BestDistance)
			{
				Best = Id;
				BestDistance = Distance;
			}
		}
		if (!Best.IsNone()) return Best;
	}
	return CurrentPartId;
}

int32 ResolveEnemyLink(const TArray<FBattleEnemyLinks>& Links, const int32 FromSlot,
	const EPartMoveDirection Direction, TFunctionRef<bool(int32)> IsSelectable)
{
	if (!Links.IsValidIndex(FromSlot)) return INDEX_NONE;
	int32 Current = FromSlot;
	// 적 수만큼만 따라가므로 고리 연결에서도 끝난다.
	for (int32 Step = 0; Step < Links.Num(); ++Step)
	{
		const FBattleEnemyLinks& Entry = Links[Current];
		const int32 Next = Direction == EPartMoveDirection::Up ? Entry.Up
			: Direction == EPartMoveDirection::Down ? Entry.Down
			: Direction == EPartMoveDirection::Left ? Entry.Left : Entry.Right;
		if (!Links.IsValidIndex(Next) || Next == FromSlot) return INDEX_NONE;
		if (IsSelectable(Next)) return Next;
		Current = Next;
	}
	return INDEX_NONE;
}

int32 FindFirstSelectableSlot(const int32 Count, TFunctionRef<bool(int32)> IsSelectable)
{
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		if (IsSelectable(Slot)) return Slot;
	}
	return INDEX_NONE;
}

void UBattleTargetingController::Initialize(UBattleRuntime* InRuntime)
{
	Shutdown();
	Runtime = InRuntime;
	if (!Runtime) return;
	PartHandle = Runtime->OnPartStateChanged.AddWeakLambda(this, [this](FGuid, FName, EPartState) { RefreshSelection(); });
	DeathHandle = Runtime->OnUnitDied.AddWeakLambda(this, [this](FGuid) { RefreshSelection(); });
	EndHandle = Runtime->OnBattleEnded.AddWeakLambda(this, [this](EBattleResult) { Shutdown(); });
}

void UBattleTargetingController::Shutdown()
{
	if (Runtime)
	{
		Runtime->OnPartStateChanged.Remove(PartHandle);
		Runtime->OnUnitDied.Remove(DeathHandle);
		Runtime->OnBattleEnded.Remove(EndHandle);
	}
	Runtime = nullptr;
	LastSelectedParts.Reset();
	ApplySelection(FGuid(), NAME_None);
}

const FBattleUnitRuntime* UBattleTargetingController::FindSelectableUnit(FGuid UnitInstanceId) const
{
	if (!Runtime || Runtime->GetBattlePhase() != EBattlePhase::InProgress) return nullptr;
	const FBattleUnitRuntime* Unit = Runtime->FindUnitRuntime(UnitInstanceId);
	return Unit && Unit->Definition && !Unit->IsDead() ? Unit : nullptr;
}

FName UBattleTargetingController::ResolvePart(const FBattleUnitRuntime& Unit) const
{
	const FName* Remembered = LastSelectedParts.Find(Unit.UnitInstanceId);
	const FName Preferred = Remembered ? *Remembered : Unit.Definition->InitialTargetPartId;
	const FPartRuntime* Part = Unit.FindPart(Preferred);
	if (Part && Part->State != EPartState::Severed) return Preferred;
	for (const bool bCore : {true, false})
	{
		for (const FPartDefinition& Definition : Unit.Definition->Parts)
		{
			Part = Unit.FindPart(Definition.PartId);
			if (Definition.bCorePart == bCore && Part && Part->State != EPartState::Severed
				&& (bCore || !Part->bProtected)) return Part->PartId;
		}
	}
	return NAME_None;
}

void UBattleTargetingController::ApplySelection(FGuid UnitInstanceId, FName PartId)
{
	if (UnitInstanceId.IsValid()) LastSelectedParts.Add(UnitInstanceId, PartId);
	if (Selection.UnitInstanceId == UnitInstanceId && Selection.PartId == PartId) return;
	Selection.UnitInstanceId = UnitInstanceId;
	Selection.PartId = PartId;
	OnSelectionChanged.Broadcast(Selection);
}

EBattleTargetSelectionFailure UBattleTargetingController::SelectUnit(FGuid UnitInstanceId)
{
	if (!Runtime || Runtime->GetBattlePhase() != EBattlePhase::InProgress) return EBattleTargetSelectionFailure::BattleUnavailable;
	const FBattleUnitRuntime* Unit = FindSelectableUnit(UnitInstanceId);
	if (!Unit) return EBattleTargetSelectionFailure::UnitUnavailable;
	ApplySelection(UnitInstanceId, ResolvePart(*Unit));
	return EBattleTargetSelectionFailure::None;
}

EBattleTargetSelectionFailure UBattleTargetingController::SelectPart(FGuid UnitInstanceId, FName PartId)
{
	if (!Runtime || Runtime->GetBattlePhase() != EBattlePhase::InProgress) return EBattleTargetSelectionFailure::BattleUnavailable;
	const FBattleUnitRuntime* Unit = FindSelectableUnit(UnitInstanceId);
	if (!Unit) return EBattleTargetSelectionFailure::UnitUnavailable;
	const FPartRuntime* Part = Unit->FindPart(PartId);
	if (!Part || Part->State == EPartState::Severed) return EBattleTargetSelectionFailure::PartUnavailable;
	ApplySelection(UnitInstanceId, PartId);
	return EBattleTargetSelectionFailure::None;
}

bool UBattleTargetingController::MovePart(const EPartMoveDirection Direction, TFunctionRef<bool(FName, double&)> GetAnchorX)
{
	const FBattleUnitRuntime* Unit = FindSelectableUnit(Selection.UnitInstanceId);
	if (!Unit) return false;
	const FName Target = ResolvePartMove(Unit->Definition->PartSelectionLayers, Selection.PartId, Direction,
		[Unit](const FName PartId)
		{
			const FPartRuntime* Part = Unit->FindPart(PartId);
			return Part && Part->State != EPartState::Severed;
		}, GetAnchorX);
	if (Target.IsNone() || Target == Selection.PartId) return false;
	ApplySelection(Unit->UnitInstanceId, Target);
	return true;
}

void UBattleTargetingController::RefreshSelection()
{
	if (!Selection.UnitInstanceId.IsValid()) return;
	if (const FBattleUnitRuntime* Unit = FindSelectableUnit(Selection.UnitInstanceId))
	{
		ApplySelection(Unit->UnitInstanceId, ResolvePart(*Unit));
	}
	else ApplySelection(FGuid(), NAME_None);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartSelectionNavigationTest, "ProjectTAL.P55.PartSelectionNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPartSelectionNavigationTest::RunTest(const FString& Parameters)
{
	// 합성 비인간형 5계층: 부위 수 1 / 3 / 전부 절단 / 4 / 2. 값은 기준 X(cm).
	const TArray<TArray<TPair<FName, double>>> Rows = {
		{{TEXT("h"), 0.0}},
		{{TEXT("a"), -10.0}, {TEXT("b"), 0.0}, {TEXT("c"), 10.0}},
		{{TEXT("s1"), -5.0}, {TEXT("s2"), 5.0}},
		{{TEXT("t"), -30.0}, {TEXT("p"), -5.0}, {TEXT("q"), 5.0}, {TEXT("r"), 20.0}},
		{{TEXT("u"), -5.0}, {TEXT("v"), 5.0}}};
	TArray<FPartSelectionLayer> Layers;
	TMap<FName, double> Anchors;
	for (const TArray<TPair<FName, double>>& Row : Rows)
	{
		FPartSelectionLayer& Layer = Layers.AddDefaulted_GetRef();
		for (const TPair<FName, double>& Entry : Row)
		{
			Layer.PartIds.Add(Entry.Key);
			Anchors.Add(Entry.Key, Entry.Value);
		}
	}
	TSet<FName> Severed = {TEXT("s1"), TEXT("s2")};
	// 선택 가능 판정은 MovePart와 같이 절단만 제외한다. p는 보호 부위로 가정하며 선택 후보에 그대로 남는다.
	const auto Move = [&](const TArray<FPartSelectionLayer>& InLayers, const TCHAR* From, const EPartMoveDirection Direction)
	{
		return ResolvePartMove(InLayers, FName(From), Direction,
			[&Severed](const FName Id) { return !Severed.Contains(Id); },
			[&Anchors](const FName Id, double& OutX)
			{
				const double* X = Anchors.Find(Id);
				OutX = X ? *X : 0.0;
				return X != nullptr;
			});
	};
	const auto Expect = [&](const TCHAR* What, const TCHAR* From, const EPartMoveDirection Direction, const TCHAR* Expected)
	{
		TestEqual(What, Move(Layers, From, Direction), FName(Expected));
	};
	using D = EPartMoveDirection;
	Expect(TEXT("W 최상단 경계 유지"), TEXT("h"), D::Up, TEXT("h"));
	Expect(TEXT("S 최하단 경계 유지"), TEXT("v"), D::Down, TEXT("v"));
	Expect(TEXT("A 왼쪽 끝 유지"), TEXT("a"), D::Left, TEXT("a"));
	Expect(TEXT("D 오른쪽 끝 유지"), TEXT("c"), D::Right, TEXT("c"));
	Expect(TEXT("A/D 계층에 자기 하나뿐이면 유지"), TEXT("h"), D::Right, TEXT("h"));
	Expect(TEXT("S 빈 계층 건너뛰기 + 동률은 배열 앞쪽(보호 부위 p 포함)"), TEXT("b"), D::Down, TEXT("p"));
	Expect(TEXT("S 더 가까운 후보 우선"), TEXT("c"), D::Down, TEXT("q"));
	Expect(TEXT("W 빈 계층 건너뛰기 + 동률은 배열 앞쪽"), TEXT("p"), D::Up, TEXT("a"));
	Expect(TEXT("S 인접 계층 근접"), TEXT("r"), D::Down, TEXT("v"));
	Expect(TEXT("W 한 칸"), TEXT("a"), D::Up, TEXT("h"));

	Severed.Add(TEXT("q"));
	Expect(TEXT("D 절단 건너뛰기"), TEXT("p"), D::Right, TEXT("r"));
	Expect(TEXT("A 절단 건너뛰기"), TEXT("r"), D::Left, TEXT("p"));
	Expect(TEXT("S 절단 후보 제외"), TEXT("c"), D::Down, TEXT("r"));
	Severed.Add(TEXT("r"));
	Expect(TEXT("D 방향 끝까지 절단이면 유지"), TEXT("p"), D::Right, TEXT("p"));
	Severed.Add(TEXT("b"));
	Severed.Add(TEXT("c"));
	Expect(TEXT("A/D 남은 부위가 자기 하나뿐이면 유지"), TEXT("a"), D::Right, TEXT("a"));
	Severed.Remove(TEXT("b"));
	Severed.Remove(TEXT("c"));
	Severed.Remove(TEXT("q"));
	Severed.Remove(TEXT("r"));

	// 유효 계층이 1번 계층 하나만 남으면 W/S 유지
	TSet<FName> SavedSevered = Severed;
	for (const FName Id : {FName(TEXT("h")), FName(TEXT("t")), FName(TEXT("p")), FName(TEXT("q")), FName(TEXT("r")),
		FName(TEXT("u")), FName(TEXT("v"))})
	{
		Severed.Add(Id);
	}
	Expect(TEXT("유효 계층 하나면 W 유지"), TEXT("b"), D::Up, TEXT("b"));
	Expect(TEXT("유효 계층 하나면 S 유지"), TEXT("b"), D::Down, TEXT("b"));
	Expect(TEXT("유효 계층 하나여도 A 이동"), TEXT("b"), D::Left, TEXT("a"));
	Severed = SavedSevered;

	Expect(TEXT("현재 부위 절단이면 동작 없음"), TEXT("s1"), D::Up, TEXT("None"));
	Expect(TEXT("현재 부위가 행에 없으면 동작 없음"), TEXT("zzz"), D::Left, TEXT("None"));
	Expect(TEXT("현재 부위 None이면 동작 없음"), TEXT("None"), D::Down, TEXT("None"));
	TestEqual(TEXT("행 데이터가 비면 동작 없음"), Move({}, TEXT("h"), D::Down), FName());
	Anchors.Remove(TEXT("b"));
	Expect(TEXT("기준 X 조회 실패면 W/S 유지"), TEXT("b"), D::Down, TEXT("b"));
	return true;
}
#endif
