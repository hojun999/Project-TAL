#include "PartyEquipmentState.h"

#include "Battle/Runtime/UnitDefinition.h"
#include "EquipmentDefinition.h"

namespace
{
	FEquipmentEquipResult Success()
	{
		FEquipmentEquipResult Result;
		Result.bSuccess = true;
		return Result;
	}

	FEquipmentEquipResult Fail(const EEquipmentEquipFailure Failure)
	{
		FEquipmentEquipResult Result;
		Result.Failure = Failure;
		return Result;
	}

	bool IsValidSlot(const EEquipmentSlot Slot)
	{
		return Slot >= EEquipmentSlot::MainHand && Slot <= EEquipmentSlot::RightLeg;
	}
}

bool UPartyEquipmentState::AddEquipment(const FEquipmentInstance& EquipmentInstance)
{
	if (!EquipmentInstance.EquipmentInstanceId.IsValid() || !IsValid(EquipmentInstance.Definition))
	{
		return false;
	}
	FString Error;
	if (!EquipmentInstance.Definition->ValidateDefinition(Error)
		|| Inventory.Equipment.ContainsByPredicate([&EquipmentInstance](const FEquipmentInstance& Existing)
		{
			return Existing.EquipmentInstanceId == EquipmentInstance.EquipmentInstanceId;
		}))
	{
		return false;
	}
	Inventory.Equipment.Add(EquipmentInstance);
	return true;
}

bool UPartyEquipmentState::CreateAndAddEquipment(UEquipmentDefinition* Definition,
	FEquipmentInstance& OutEquipmentInstance)
{
	FString Error;
	if (!FEquipmentInstance::CreateEquipmentInstance(Definition, OutEquipmentInstance, Error))
	{
		return false;
	}
	return AddEquipment(OutEquipmentInstance);
}

bool UPartyEquipmentState::RegisterCharacter(const FGuid CharacterId, UUnitDefinition* UnitDefinition)
{
	if (!CharacterId.IsValid() || !IsValid(UnitDefinition))
	{
		return false;
	}
	FString Error;
	if (!UnitDefinition->ValidateDefinition(Error)
		|| Characters.ContainsByPredicate([CharacterId](const FCharacterEquipmentState& Existing)
		{
			return Existing.CharacterId == CharacterId;
		}))
	{
		return false;
	}
	FCharacterEquipmentState& Character = Characters.AddDefaulted_GetRef();
	Character.CharacterId = CharacterId;
	Character.UnitDefinition = UnitDefinition;
	return true;
}

FEquipmentEquipResult UPartyEquipmentState::TryEquip(const FGuid CharacterId, const EEquipmentSlot Slot,
	const FGuid EquipmentInstanceId)
{
	if (!CharacterId.IsValid())
	{
		return Fail(EEquipmentEquipFailure::InvalidCharacterId);
	}
	if (!EquipmentInstanceId.IsValid())
	{
		return Fail(EEquipmentEquipFailure::InvalidEquipmentInstanceId);
	}
	FCharacterEquipmentState* Character = Characters.FindByPredicate([CharacterId](const FCharacterEquipmentState& Existing)
	{
		return Existing.CharacterId == CharacterId;
	});
	if (!Character)
	{
		return Fail(EEquipmentEquipFailure::UnknownCharacter);
	}
	if (!IsValidSlot(Slot))
	{
		return Fail(EEquipmentEquipFailure::InvalidSlot);
	}
	const FEquipmentInstance* Equipment = Inventory.Equipment.FindByPredicate([EquipmentInstanceId](const FEquipmentInstance& Existing)
	{
		return Existing.EquipmentInstanceId == EquipmentInstanceId;
	});
	if (!Equipment)
	{
		return Fail(EEquipmentEquipFailure::EquipmentNotOwned);
	}
	if (!IsValid(Equipment->Definition))
	{
		return Fail(EEquipmentEquipFailure::InvalidDefinition);
	}
	FString Error;
	if (!Equipment->Definition->ValidateDefinition(Error))
	{
		return Fail(EEquipmentEquipFailure::InvalidDefinition);
	}
	if (Equipment->Definition->EquipSlot != Slot)
	{
		return Fail(EEquipmentEquipFailure::SlotMismatch);
	}
	for (const TPair<EEquipmentSlot, FGuid>& Equipped : Character->EquippedInstanceIds)
	{
		if (Equipped.Value == EquipmentInstanceId)
		{
			return Fail(EEquipmentEquipFailure::AlreadyEquipped);
		}
	}
	for (const FCharacterEquipmentState& Existing : Characters)
	{
		if (Existing.CharacterId != CharacterId)
		{
			for (const TPair<EEquipmentSlot, FGuid>& Equipped : Existing.EquippedInstanceIds)
			{
				if (Equipped.Value == EquipmentInstanceId)
				{
					return Fail(EEquipmentEquipFailure::EquippedByOtherCharacter);
				}
			}
		}
	}
	const UUnitDefinition* Unit = Character->UnitDefinition;
	if (!IsValid(Unit))
	{
		return Fail(EEquipmentEquipFailure::InvalidDefinition);
	}
	const bool bAllowed = Equipment->Definition->EquipmentType == EEquipmentType::Weapon
		? Unit->AllowedWeaponClassIds.Contains(Equipment->Definition->WeaponData.WeaponClassId)
		: Unit->AllowedArmorClassIds.Contains(Equipment->Definition->ArmorData.ArmorClassId);
	if (!bAllowed)
	{
		return Fail(EEquipmentEquipFailure::ClassNotAllowed);
	}
	Character->EquippedInstanceIds.Add(Slot, EquipmentInstanceId);
	return Success();
}

FEquipmentEquipResult UPartyEquipmentState::TryUnequip(const FGuid CharacterId, const EEquipmentSlot Slot)
{
	if (!CharacterId.IsValid())
	{
		return Fail(EEquipmentEquipFailure::InvalidCharacterId);
	}
	FCharacterEquipmentState* Character = Characters.FindByPredicate([CharacterId](const FCharacterEquipmentState& Existing)
	{
		return Existing.CharacterId == CharacterId;
	});
	if (!Character)
	{
		return Fail(EEquipmentEquipFailure::UnknownCharacter);
	}
	if (!IsValidSlot(Slot))
	{
		return Fail(EEquipmentEquipFailure::InvalidSlot);
	}
	if (!Character->EquippedInstanceIds.Remove(Slot))
	{
		return Fail(EEquipmentEquipFailure::EmptySlot);
	}
	return Success();
}

bool UPartyEquipmentState::GetCharacterState(const FGuid CharacterId, FCharacterEquipmentState& OutState) const
{
	OutState = FCharacterEquipmentState();
	if (const FCharacterEquipmentState* Character = Characters.FindByPredicate([CharacterId](const FCharacterEquipmentState& Existing)
	{
		return Existing.CharacterId == CharacterId;
	}))
	{
		OutState = *Character;
		return true;
	}
	return false;
}
