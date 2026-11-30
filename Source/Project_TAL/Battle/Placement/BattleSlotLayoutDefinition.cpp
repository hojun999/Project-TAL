#include "BattleSlotLayoutDefinition.h"
#include "Misc/DataValidation.h"

bool UBattleSlotLayoutDefinition::ValidateDefinition(FString& Error) const
{
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (!Slots[Index].SlotId.IsValid() || Slots[Index].Position.ContainsNaN())
		{
			Error = TEXT("슬롯 ID 또는 위치가 유효하지 않습니다.");
			return false;
		}
		for (int32 Previous = 0; Previous < Index; ++Previous)
			if (Slots[Previous].SlotId == Slots[Index].SlotId)
			{
				Error = TEXT("슬롯 ID가 중복됩니다.");
				return false;
			}
	}
	Error.Reset();
	return true;
}

#if WITH_EDITOR
EDataValidationResult UBattleSlotLayoutDefinition::IsDataValid(FDataValidationContext& Context) const
{
	FString Error;
	if (ValidateDefinition(Error)) return EDataValidationResult::Valid;
	Context.AddError(FText::FromString(Error));
	return EDataValidationResult::Invalid;
}
#endif
