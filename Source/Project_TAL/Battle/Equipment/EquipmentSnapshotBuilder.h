#pragma once

#include "CoreMinimal.h"

struct FCharacterEquipmentState;
struct FEquipmentSnapshot;
struct FPartyInventory;
class UUnitDefinition;

class PROJECT_TAL_API FEquipmentSnapshotBuilder
{
public:
	static bool Build(const FPartyInventory& Inventory, const FCharacterEquipmentState& CharacterState,
		const UUnitDefinition& UnitDefinition, FEquipmentSnapshot& OutSnapshot, FString& OutError);
};
