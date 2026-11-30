#pragma once

#include "CoreMinimal.h"
#include "EquipmentTypes.h"
#include "EquipmentStateTypes.generated.h"

class UUnitDefinition;

UENUM(BlueprintType)
enum class EEquipmentEquipFailure : uint8
{
	None,
	InvalidCharacterId,
	InvalidEquipmentInstanceId,
	UnknownCharacter,
	EquipmentNotOwned,
	InvalidSlot,
	InvalidDefinition,
	SlotMismatch,
	AlreadyEquipped,
	EquippedByOtherCharacter,
	ClassNotAllowed,
	EmptySlot
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FEquipmentEquipResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	bool bSuccess = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	EEquipmentEquipFailure Failure = EEquipmentEquipFailure::None;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FPartyInventory
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	TArray<FEquipmentInstance> Equipment;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FCharacterEquipmentState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	FGuid CharacterId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	TObjectPtr<UUnitDefinition> UnitDefinition = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	TMap<EEquipmentSlot, FGuid> EquippedInstanceIds;
};
