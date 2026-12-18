#include "BattleEncounterDefinition.h"
#include "Battle/Placement/BattleSlotLayoutDefinition.h"
#include "Battle/Placement/BattleUnitLayoutDefinition.h"
#include "Battle/View/UnitVisualDefinition.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Misc/DataValidation.h"
#include "Project_TAL.h"

bool UBattleEncounterDefinition::ResolveTransform(const FBattleSlotId& Slot, FTransform& Transform, FString& Error) const
{
	if (!Slot.IsValid() || !SlotLayout || !UnitLayout) { Error = TEXT("배치 모듈 또는 슬롯 ID가 없습니다."); return false; }
	const FBattleSlotPosition* Position = SlotLayout->Slots.FindByPredicate([&](const auto& Entry) { return Entry.SlotId == Slot; });
	const FBattleUnitPlacement* Unit = UnitLayout->Units.FindByPredicate([&](const auto& Entry) { return Entry.SlotId == Slot; });
	if (!Position || !Unit) { Error = FString::Printf(TEXT("점유 슬롯 %d:%d의 배치가 없습니다."), int32(Slot.Side), Slot.Index); return false; }
	Transform = Unit->RelativeTransform * FTransform(Position->Position);
	if (!Transform.IsValid()) { Error = TEXT("합성된 유닛 Transform이 유효하지 않습니다."); return false; }
	Error.Reset();
	return true;
}

bool UBattleEncounterDefinition::ValidateDefinition(FString& Error) const
{
	if (StageMap.IsNull() || !SlotLayout || !UnitLayout || EnemyVisuals.IsEmpty())
	{ Error = TEXT("Stage, 배치 모듈 또는 적 구성이 없습니다."); return false; }
	if (!SlotLayout->ValidateDefinition(Error) || !UnitLayout->ValidateDefinition(Error)) return false;
	if (!OverallCamera.IsValid()) { Error = TEXT("Encounter.OverallCamera 값이 유효하지 않습니다."); return false; }
	if (FocusCameras.Num() != EnemyVisuals.Num())
	{
		Error = FString::Printf(TEXT("Encounter.FocusCameras(%d)와 EnemyVisuals(%d) 수가 다릅니다."),
			FocusCameras.Num(), EnemyVisuals.Num());
		return false;
	}
	for (int32 Index = 0; Index < FocusCameras.Num(); ++Index)
	{
		if (!FocusCameras[Index].IsValid())
		{
			Error = FString::Printf(TEXT("Encounter.FocusCameras[%d] 값이 유효하지 않습니다."), Index);
			return false;
		}
	}
	if (!EnemyLinks.IsEmpty() && EnemyLinks.Num() != EnemyVisuals.Num())
	{
		Error = FString::Printf(TEXT("Encounter.EnemyLinks(%d)와 EnemyVisuals(%d) 수가 다릅니다."),
			EnemyLinks.Num(), EnemyVisuals.Num());
		return false;
	}
	for (int32 Index = 0; Index < EnemyLinks.Num(); ++Index)
	{
		const FBattleEnemyLinks& Links = EnemyLinks[Index];
		const TPair<const TCHAR*, int32> Entries[] = {{TEXT("Up"), Links.Up}, {TEXT("Down"), Links.Down},
			{TEXT("Left"), Links.Left}, {TEXT("Right"), Links.Right}};
		for (const TPair<const TCHAR*, int32>& Entry : Entries)
		{
			if (Entry.Value != INDEX_NONE && (Entry.Value < 0 || Entry.Value >= EnemyVisuals.Num() || Entry.Value == Index))
			{
				Error = FString::Printf(TEXT("Encounter.EnemyLinks[%d].%s=%d: -1이거나 자기 자신이 아닌 적 슬롯 번호여야 합니다."),
					Index, Entry.Key, Entry.Value);
				return false;
			}
		}
	}
	for (int32 Index = 0; Index < EnemyVisuals.Num(); ++Index)
	{
		if (!EnemyVisuals[Index] || !EnemyVisuals[Index]->ValidateDefinition(Error))
		{ if (Error.IsEmpty()) Error = TEXT("적 외형이 없습니다."); return false; }
		FBattleSlotId Slot; Slot.Side = EBattleSide::Enemy; Slot.Index = Index;
		FTransform Transform;
		if (!ResolveTransform(Slot, Transform, Error)) return false;
	}
	Error.Reset();
	return true;
}

bool UBattleEncounterDefinition::MatchesWorld(const UWorld* World) const
{
	if (!World) return false;
	FString Package = World->GetOutermost()->GetName();
	if (!World->StreamingLevelsPrefix.IsEmpty())
	{
		const int32 Slash = Package.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		FString Name = Package.Mid(Slash + 1);
		Name.RemoveFromStart(World->StreamingLevelsPrefix);
		Package = Package.Left(Slash + 1) + Name;
	}
	return StageMap.ToSoftObjectPath().GetLongPackageName() == Package;
}

bool UBattleEncounterDefinition::BuildEnemyParticipants(TArray<FBattleParticipantInput>& Participants, FString& Error) const
{
	Participants.Reset();
	if (!ValidateDefinition(Error)) return false;
	for (UUnitVisualDefinition* Visual : EnemyVisuals) Participants.AddDefaulted_GetRef().Definition = Visual->UnitDefinition;
	return true;
}

bool UBattleEncounterDefinition::ValidateForBattle(UObject* WorldContextObject, int32 AllyCount, FString& Error) const
{
	if (!ValidateDefinition(Error))
	{
		UE_LOG(LogProject_TAL, Error, TEXT("Encounter validation failed: %s (Asset=%s)"), *Error, *GetPathName());
		return false;
	}
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!MatchesWorld(World)) { Error = TEXT("현재 맵과 Encounter StageMap이 다릅니다."); return false; }
	if (AllyCount <= 0) { Error = TEXT("아군이 없습니다."); return false; }
	for (int32 Index = 0; Index < AllyCount; ++Index)
	{
		FBattleSlotId Slot; Slot.Index = Index;
		FTransform Transform;
		if (!ResolveTransform(Slot, Transform, Error)) return false;
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UBattleEncounterDefinition::IsDataValid(FDataValidationContext& Context) const
{
	FString Error;
	if (ValidateDefinition(Error)) return EDataValidationResult::Valid;
	Context.AddError(FText::FromString(Error));
	return EDataValidationResult::Invalid;
}
#endif
