#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "EquipmentStateTypes.h"
#include "PartyEquipmentState.generated.h"

class UUnitDefinition;
class UEquipmentDefinition;

UCLASS(BlueprintType)
class PROJECT_TAL_API UPartyEquipmentState : public UObject
{
	GENERATED_BODY()

public:
	bool AddEquipment(const FEquipmentInstance& EquipmentInstance);

	UFUNCTION(BlueprintCallable, Category = "Equipment")
	bool CreateAndAddEquipment(UEquipmentDefinition* Definition, FEquipmentInstance& OutEquipmentInstance);

	UFUNCTION(BlueprintCallable, Category = "Equipment")
	bool RegisterCharacter(FGuid CharacterId, UUnitDefinition* UnitDefinition);

	UFUNCTION(BlueprintCallable, Category = "Equipment")
	FEquipmentEquipResult TryEquip(FGuid CharacterId, EEquipmentSlot Slot, FGuid EquipmentInstanceId);

	UFUNCTION(BlueprintCallable, Category = "Equipment")
	FEquipmentEquipResult TryUnequip(FGuid CharacterId, EEquipmentSlot Slot);

	UFUNCTION(BlueprintPure, Category = "Equipment")
	FPartyInventory GetInventory() const { return Inventory; }

	UFUNCTION(BlueprintPure, Category = "Equipment")
	bool GetCharacterState(FGuid CharacterId, FCharacterEquipmentState& OutState) const;

private:
	UPROPERTY()
	FPartyInventory Inventory;

	UPROPERTY()
	TArray<FCharacterEquipmentState> Characters;
};
