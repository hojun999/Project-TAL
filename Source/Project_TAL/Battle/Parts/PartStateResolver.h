#pragma once

#include "CoreMinimal.h"
#include "PartRuntimeTypes.h"
#include "PartStateResolver.generated.h"

struct PROJECT_TAL_API FPartStateTransitionInput
{
	EPartState PreviousState = EPartState::Normal;
	int32 CurrentHP = 0;
	int32 BluntAccumulation = 0;
	int32 SlashAccumulation = 0;
	FPartTypeDefinition BluntDefinition;
	FPartTypeDefinition SlashDefinition;
};

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FPartStateTransitionResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	FGuid TargetUnitInstanceId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	FName TargetPartId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	EPartState PreviousState = EPartState::Normal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	EPartState FinalState = EPartState::Normal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	bool bTransitioned = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	int32 PartHPBeforeDirectDamage = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	int32 PartHPAfterDirectDamage = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	int32 SeveringAdditionalHPDamage = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Part State")
	TArray<FName> SeveredDependentPartIds;
};

class PROJECT_TAL_API FPartStateResolver
{
public:
	static EPartState Resolve(const FPartStateTransitionInput& Input);
};
