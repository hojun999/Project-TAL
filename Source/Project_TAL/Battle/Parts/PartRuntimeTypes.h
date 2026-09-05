#pragma once

#include "CoreMinimal.h"
#include "PartRuntimeTypes.generated.h"

UENUM(BlueprintType)
enum class EAttackType : uint8
{
	Blunt,
	Slash
};

UENUM(BlueprintType)
enum class EPartState : uint8
{
	Normal,
	Disabled,
	Damaged,
	Severed
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FPartTypeDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attack Type")
	bool bOverrideDamageMultiplier = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attack Type", meta = (ClampMin = "0.0", EditCondition = "bOverrideDamageMultiplier"))
	float DamageMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attack Type")
	bool bCanDestroy = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attack Type", meta = (ClampMin = "0", EditCondition = "bCanDestroy"))
	int32 DestructionResistance = 0;
};
