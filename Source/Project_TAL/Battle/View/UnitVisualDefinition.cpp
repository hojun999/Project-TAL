#include "UnitVisualDefinition.h"

#include "Battle/Runtime/UnitDefinition.h"
#include "PaperFlipbook.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

const FVisualPartDefinition* UUnitVisualDefinition::FindVisualPart(const FName VisualPartId) const
{
	return VisualPartId.IsNone() ? nullptr : Parts.FindByPredicate([VisualPartId](const FVisualPartDefinition& Part)
	{
		return Part.VisualPartId == VisualPartId;
	});
}

bool UUnitVisualDefinition::ValidateDefinition(FString& OutError) const
{
	OutError.Reset();
	const auto Fail = [this, &OutError](const FString& Message)
	{
		OutError = FString::Printf(TEXT("%s: %s"), *GetPathName(), *Message);
		return false;
	};

	FString UnitError;
	if (!UnitDefinition || !UnitDefinition->ValidateDefinition(UnitError))
	{
		return Fail(UnitDefinition ? UnitError : TEXT("UnitDefinition is required."));
	}
	if (Parts.IsEmpty())
	{
		return Fail(TEXT("Parts must not be empty."));
	}
	if (!UnitFocusLocalTransform.IsValid())
	{
		return Fail(TEXT("UnitFocusLocalTransform must be finite."));
	}

	TSet<FName> VisualIds;
	for (const FVisualPartDefinition& Part : Parts)
	{
		if (Part.VisualPartId.IsNone() || VisualIds.Contains(Part.VisualPartId))
		{
			return Fail(FString::Printf(TEXT("VisualPartId=%s is None or duplicated."), *Part.VisualPartId.ToString()));
		}
		VisualIds.Add(Part.VisualPartId);
	}

	TMap<FName, TSet<FName>> VisualIdsByGameplayPart;
	TMap<FName, int32> FocusCountByGameplayPart;
	for (const FVisualPartDefinition& Part : Parts)
	{
		const FString Label = FString::Printf(TEXT("VisualPart=%s"), *Part.VisualPartId.ToString());
		if (!UnitDefinition->FindPartDefinition(Part.GameplayPartId))
		{
			return Fail(Label + TEXT(": GameplayPartId is missing."));
		}
		if (!Part.ParentVisualPartId.IsNone()
			&& (Part.ParentVisualPartId == Part.VisualPartId || !VisualIds.Contains(Part.ParentVisualPartId)))
		{
			return Fail(Label + TEXT(": ParentVisualPartId is missing or references itself."));
		}
		if (!Part.RelativeTransform.IsValid() || !Part.FocusLocalTransform.IsValid())
		{
			return Fail(Label + TEXT(": transforms must be finite."));
		}
		if (!Part.NormalFlipbook || !Part.DisabledFlipbook || !Part.DamagedFlipbook
			|| !Part.ActionFlipbook || !Part.HitFlipbook || !Part.DeathFlipbook)
		{
			return Fail(Label + TEXT(": all six flipbooks are required."));
		}
		for (const UPaperFlipbook* Flipbook : {Part.NormalFlipbook.Get(), Part.DisabledFlipbook.Get(),
			Part.DamagedFlipbook.Get(), Part.ActionFlipbook.Get(), Part.HitFlipbook.Get(), Part.DeathFlipbook.Get()})
		{
			if (Flipbook->GetNumFrames() < 1 || !FMath::IsFinite(Flipbook->GetFramesPerSecond())
				|| Flipbook->GetFramesPerSecond() <= 0.0f || !FMath::IsFinite(Flipbook->GetTotalDuration())
				|| Flipbook->GetTotalDuration() <= 0.0f)
			{
				return Fail(Label + TEXT(": flipbooks require frames and finite positive FPS/duration."));
			}
		}
		VisualIdsByGameplayPart.FindOrAdd(Part.GameplayPartId).Add(Part.VisualPartId);
		FocusCountByGameplayPart.FindOrAdd(Part.GameplayPartId) += Part.bGameplayPartFocus ? 1 : 0;
	}

	for (const FPartDefinition& GameplayPart : UnitDefinition->Parts)
	{
		const TSet<FName>* MappedIds = VisualIdsByGameplayPart.Find(GameplayPart.PartId);
		if (!MappedIds || MappedIds->Num() != GameplayPart.VisualPartIds.Num())
		{
			return Fail(FString::Printf(TEXT("GameplayPart=%s: VisualPartIds mapping does not match."), *GameplayPart.PartId.ToString()));
		}
		for (const FName VisualId : GameplayPart.VisualPartIds)
		{
			if (!MappedIds->Contains(VisualId))
			{
				return Fail(FString::Printf(TEXT("GameplayPart=%s: VisualPartId=%s is missing from visual definition."),
					*GameplayPart.PartId.ToString(), *VisualId.ToString()));
			}
		}
		if (FocusCountByGameplayPart.FindRef(GameplayPart.PartId) != 1)
		{
			return Fail(FString::Printf(TEXT("GameplayPart=%s requires exactly one focus visual part."), *GameplayPart.PartId.ToString()));
		}
	}

	// ponytail: 검증 대상은 작은 파츠 배열이다. 대규모 그래프가 필요해지면 단일 DFS로 바꾼다.
	for (const FVisualPartDefinition& Part : Parts)
	{
		TSet<FName> Parents;
		for (const FVisualPartDefinition* Parent = &Part; Parent; Parent = FindVisualPart(Parent->ParentVisualPartId))
		{
			if (Parents.Contains(Parent->VisualPartId))
			{
				return Fail(FString::Printf(TEXT("VisualPart=%s: ParentVisualPartId cycle."), *Part.VisualPartId.ToString()));
			}
			Parents.Add(Parent->VisualPartId);
		}
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UUnitVisualDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult SuperResult = Super::IsDataValid(Context);
	FString Error;
	if (!ValidateDefinition(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}
	return SuperResult == EDataValidationResult::Invalid ? SuperResult : EDataValidationResult::Valid;
}
#endif
