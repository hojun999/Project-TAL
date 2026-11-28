#include "BattleUnitLayoutDefinition.h"
#include "Misc/DataValidation.h"

bool UBattleUnitLayoutDefinition::ValidateDefinition(FString& Error) const
{
	for (int32 Index = 0; Index < Units.Num(); ++Index)
	{
		const FVector Scale = Units[Index].RelativeTransform.GetScale3D();
		if (!Units[Index].SlotId.IsValid() || !Units[Index].RelativeTransform.IsValid()
			|| FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y) || FMath::IsNearlyZero(Scale.Z))
		{
			Error = TEXT("유닛 슬롯 ID 또는 Transform이 유효하지 않습니다.");
			return false;
		}
		for (int32 Previous = 0; Previous < Index; ++Previous)
			if (Units[Previous].SlotId == Units[Index].SlotId)
			{
				Error = TEXT("유닛 배치 슬롯 ID가 중복됩니다.");
				return false;
			}
	}
	Error.Reset();
	return true;
}

#if WITH_EDITOR
EDataValidationResult UBattleUnitLayoutDefinition::IsDataValid(FDataValidationContext& Context) const
{
	FString Error;
	if (ValidateDefinition(Error)) return EDataValidationResult::Valid;
	Context.AddError(FText::FromString(Error));
	return EDataValidationResult::Invalid;
}
#endif
