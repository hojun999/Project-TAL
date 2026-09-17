#include "BattleTargetingController.h"
#include "Battle/Runtime/BattleRuntime.h"
#include "Battle/Runtime/UnitDefinition.h"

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

void UBattleTargetingController::RefreshSelection()
{
	if (!Selection.UnitInstanceId.IsValid()) return;
	if (const FBattleUnitRuntime* Unit = FindSelectableUnit(Selection.UnitInstanceId))
	{
		ApplySelection(Unit->UnitInstanceId, ResolvePart(*Unit));
	}
	else ApplySelection(FGuid(), NAME_None);
}
