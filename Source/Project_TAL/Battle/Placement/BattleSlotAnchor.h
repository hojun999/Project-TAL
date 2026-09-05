#pragma once

#include "CoreMinimal.h"
#include "BattleSlotTypes.h"
#include "Engine/TargetPoint.h"
#include "BattleSlotAnchor.generated.h"

UCLASS()
class PROJECT_TAL_API ABattleSlotAnchor : public ATargetPoint
{
	GENERATED_BODY()

public:
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Battle Slot")
	FBattleSlotId SlotId;

#if WITH_EDITOR
	virtual void CheckForErrors() override;
#endif
};
