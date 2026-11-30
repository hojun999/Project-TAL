#pragma once

#include "CoreMinimal.h"
#include "Battle/Parts/PartRuntimeTypes.h"
#include "UnitVisualTypes.generated.h"

class UPaperFlipbook;
class UPaperFlipbookComponent;

USTRUCT(BlueprintType)
struct PROJECT_TAL_API FVisualPartDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Part")
	FName VisualPartId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Part")
	FName GameplayPartId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Part")
	FName ParentVisualPartId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Part")
	FTransform RelativeTransform;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual Part")
	int32 RenderLayer = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Focus")
	bool bGameplayPartFocus = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Focus", meta = (EditCondition = "bGameplayPartFocus"))
	FTransform FocusLocalTransform;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks")
	TObjectPtr<UPaperFlipbook> NormalFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks")
	TObjectPtr<UPaperFlipbook> DisabledFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks")
	TObjectPtr<UPaperFlipbook> DamagedFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks")
	TObjectPtr<UPaperFlipbook> ActionFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks")
	TObjectPtr<UPaperFlipbook> HitFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks")
	TObjectPtr<UPaperFlipbook> DeathFlipbook;
};

USTRUCT()
struct PROJECT_TAL_API FVisualPartRuntime
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UPaperFlipbookComponent> Component;

	EPartState LastState = EPartState::Normal;
	bool bHidden = false;
};
