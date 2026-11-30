#include "EquipmentSnapshotBuilder.h"

#include "Battle/Runtime/BattleRuntimeTypes.h"
#include "Battle/Runtime/UnitDefinition.h"
#include "Equipment/EquipmentDefinition.h"
#include "Equipment/EquipmentStateTypes.h"

bool FEquipmentSnapshotBuilder::Build(const FPartyInventory& Inventory,
	const FCharacterEquipmentState& CharacterState, const UUnitDefinition& UnitDefinition,
	FEquipmentSnapshot& OutSnapshot, FString& OutError)
{
	OutSnapshot = FEquipmentSnapshot();
	OutError.Reset();
	const auto Fail = [&OutError](const FString& Error)
	{
		OutError = Error;
		return false;
	};
	if (!CharacterState.CharacterId.IsValid() || CharacterState.UnitDefinition != &UnitDefinition)
	{
		return Fail(TEXT("Character equipment state does not match the battle participant."));
	}

	FEquipmentSnapshot Snapshot;
	for (const TPair<EEquipmentSlot, FGuid>& Equipped : CharacterState.EquippedInstanceIds)
	{
		const FEquipmentInstance* Instance = Inventory.Equipment.FindByPredicate([&Equipped](const FEquipmentInstance& Candidate)
		{
			return Candidate.EquipmentInstanceId == Equipped.Value;
		});
		FString DefinitionError;
		if (!Instance)
		{
			return Fail(FString::Printf(TEXT("Slot %d references an inventory instance that does not exist."),
				static_cast<int32>(Equipped.Key)));
		}
		if (!Instance->Definition || !Instance->Definition->ValidateDefinition(DefinitionError))
		{
			return Fail(FString::Printf(TEXT("Slot %d has an invalid definition: %s"),
				static_cast<int32>(Equipped.Key), *DefinitionError));
		}
		if (Instance->Definition->EquipSlot != Equipped.Key)
		{
			return Fail(FString::Printf(TEXT("Slot %d does not match the equipped definition slot %d."),
				static_cast<int32>(Equipped.Key), static_cast<int32>(Instance->Definition->EquipSlot)));
		}

		const UEquipmentDefinition& Definition = *Instance->Definition;
		if (Definition.EquipmentType == EEquipmentType::Weapon)
		{
			if (Equipped.Key != EEquipmentSlot::MainHand
				|| !UnitDefinition.AllowedWeaponClassIds.Contains(Definition.WeaponData.WeaponClassId))
			{
				return Fail(FString::Printf(TEXT("Slot %d weapon class is not allowed for the unit."),
					static_cast<int32>(Equipped.Key)));
			}
			Snapshot.WeaponInstanceId = Instance->EquipmentInstanceId;
			Snapshot.WeaponDefinitionId = Definition.EquipmentId;
			Snapshot.WeaponClassId = Definition.WeaponData.WeaponClassId;
			Snapshot.WeaponAttackType = Definition.WeaponData.AttackType;
			Snapshot.WeaponDamageMultiplier = Definition.WeaponData.DamageMultiplier;
			Snapshot.WeaponAccuracyModifier = Definition.WeaponData.AccuracyModifier;
			Snapshot.WeaponOperationProfile = Definition.WeaponData.OperationProfile;
			continue;
		}

		const FName* PartId = UnitDefinition.EquipmentSlotPartIds.Find(Equipped.Key);
		if (!PartId || !UnitDefinition.FindPartDefinition(*PartId)
			|| !UnitDefinition.AllowedArmorClassIds.Contains(Definition.ArmorData.ArmorClassId))
		{
			return Fail(FString::Printf(TEXT("Slot %d armor has no valid part mapping or class permission."),
				static_cast<int32>(Equipped.Key)));
		}
		Snapshot.ArmorDefenseModifiers.Add(*PartId, Definition.ArmorData.DefenseModifier);
	}
	Snapshot.bIsSet = true;
	OutSnapshot = MoveTemp(Snapshot);
	return true;
}
