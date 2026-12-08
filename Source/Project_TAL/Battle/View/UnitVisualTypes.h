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

	// 아군 백뷰(뒷모습) 전용 Flipbook. 비워 두면 BattleUnitViewActor가 정면 Flipbook을 그대로 쓴다.
	// 3안: 자산 쌍을 미래 아트 파이프라인에 맞춰 준비해 둔다. 이번 업무에서는 모두 비워 둔다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks|Back")
	TObjectPtr<UPaperFlipbook> BackNormalFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks|Back")
	TObjectPtr<UPaperFlipbook> BackDisabledFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks|Back")
	TObjectPtr<UPaperFlipbook> BackDamagedFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks|Back")
	TObjectPtr<UPaperFlipbook> BackActionFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks|Back")
	TObjectPtr<UPaperFlipbook> BackHitFlipbook;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flipbooks|Back")
	TObjectPtr<UPaperFlipbook> BackDeathFlipbook;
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
